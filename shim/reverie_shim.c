// The Windows edge of Reverie: the screen saver windows, the live preview and the Windows settings.
// The GPU draws all animations with the shaders in `shaders/animations.hlsl`.
#define _CRT_RAND_S
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <math.h>
#include "reverie_shim.h"
#include "shaders_dxbc.inc"

static const double FADE_IN_SECONDS = 1.2;
static const double FADE_OUT_SECONDS = 0.2;
static const double PREVIEW_SHUFFLE_SECONDS = 4.0;
// The end of the click that started the screen saver must not stop it.
static const double IGNORED_INPUT_SECONDS = 0.5;
// The shaders use 32-bit time. After some days it is too coarse for smooth motion, thus a new picture starts before that.
static const double NEW_PICTURE_SECONDS = 6 * 3600.0;
static const UINT DEFAULT_START_SECONDS = 300;
static const float PREVIEW_CORNER_RADIUS = 9.0f;
static const uint32_t PREVIEW_CORNER_RGB = 0x161616;  // PANEL_RGB in src/brand.blood
enum { FRAME_MILLISECONDS = 33, FRAMES_PER_SECOND = 30, MAX_DISPLAYS = 16, PREVIEW_TIMER = 1 };

// The index is the number that Blood sends. 0 = no animation. The number after the last = shuffle.
static const struct { const BYTE *code; SIZE_T size; } PIXEL_SHADER_CODE[] = {
    {NULL, 0},
#define SHADER(name) {name##_code, sizeof name##_code}
    SHADER(liquid_metal), SHADER(mesh_gradient), SHADER(neuro_noise), SHADER(ink_smoke), SHADER(halftone),
    SHADER(black_hole), SHADER(ridgelines), SHADER(topography), SHADER(kaleidoscope), SHADER(warp_speed),
#undef SHADER
};
enum { ANIMATION_COUNT = sizeof PIXEL_SHADER_CODE / sizeof *PIXEL_SHADER_CODE, SHUFFLE = ANIMATION_COUNT };

// The same layout as `Frame` in the shader file.
typedef struct {
    float width, height, seconds, corner_radius;
    float accent[4];
    float hidden_x, hidden_y, reserved[2];
    float corner_color[4];
} AnimationFrame;
_Static_assert(sizeof(AnimationFrame) == 64, "AnimationFrame layout");

static ID3D11Device *device;
static ID3D11DeviceContext *context;
static ID3D11VertexShader *vertex_shader;
static ID3D11PixelShader *pixel_shaders[ANIMATION_COUNT];
static ID3D11Buffer *frame_buffer;

static void log_error(const char *action, HRESULT result) {
    fprintf(stderr, "reverie: %s: error 0x%08lx\n", action, (unsigned long)result);
}

#define RELEASE(object) do { if (object) { IUnknown_Release((IUnknown *)(object)); (object) = NULL; } } while (0)

static void close_gpu(void) {
    for (int i = 0; i < ANIMATION_COUNT; i++) RELEASE(pixel_shaders[i]);
    RELEASE(vertex_shader);
    RELEASE(frame_buffer);
    RELEASE(context);
    RELEASE(device);
}

static bool open_gpu(void) {
    if (device) return true;
    HRESULT result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                       D3D11_SDK_VERSION, &device, NULL, &context);
    const D3D11_BUFFER_DESC description = {
        .ByteWidth = sizeof(AnimationFrame), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    if (SUCCEEDED(result)) result = ID3D11Device_CreateBuffer(device, &description, NULL, &frame_buffer);
    if (SUCCEEDED(result)) result = ID3D11Device_CreateVertexShader(device, idle_vertex_code, sizeof idle_vertex_code, NULL, &vertex_shader);
    IDXGIDevice1 *dxgi_device = NULL;
    if (SUCCEEDED(result)) result = ID3D11Device_QueryInterface(device, &IID_IDXGIDevice1, (void **)&dxgi_device);
    if (SUCCEEDED(result)) result = IDXGIDevice1_SetMaximumFrameLatency(dxgi_device, 1);
    RELEASE(dxgi_device);
    if (FAILED(result)) {
        log_error("cannot start the GPU", result);
        close_gpu();
        return false;
    }
    return true;
}

static ID3D11PixelShader *pixel_shader(uint32_t animation) {
    if (!pixel_shaders[animation]) {
        const HRESULT result = ID3D11Device_CreatePixelShader(device, PIXEL_SHADER_CODE[animation].code, PIXEL_SHADER_CODE[animation].size, NULL, &pixel_shaders[animation]);
        if (FAILED(result)) log_error("cannot make an animation", result);
    }
    return pixel_shaders[animation];
}

static float linear_channel(uint32_t rgb, int shift) {
    const float value = (float)(rgb >> shift & 0xff) / 255.0f;
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

static AnimationFrame make_frame(float width, float height, double seconds, uint32_t accent_rgb) {
    return (AnimationFrame){
        .width = width, .height = height, .seconds = (float)seconds,
        .accent = {linear_channel(accent_rgb, 16), linear_channel(accent_rgb, 8), linear_channel(accent_rgb, 0), 1},
    };
}

static bool draw_animation(ID3D11RenderTargetView *target, UINT width, UINT height, uint32_t animation, const AnimationFrame *frame) {
    ID3D11PixelShader *shader = pixel_shader(animation);
    if (!shader) return false;
    const D3D11_VIEWPORT viewport = {.Width = (float)width, .Height = (float)height, .MaxDepth = 1};
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)frame_buffer, 0, NULL, frame, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &target, NULL);
    ID3D11DeviceContext_RSSetViewports(context, 1, &viewport);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(context, vertex_shader, NULL, 0);
    ID3D11DeviceContext_PSSetShader(context, shader, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &frame_buffer);
    ID3D11DeviceContext_Draw(context, 3, 0);
    return true;
}

// A window that shows an animation.
typedef struct {
    HWND window;
    IDXGISwapChain *swap_chain;
    ID3D11RenderTargetView *target;
    UINT width, height;
} Canvas;

static void close_canvas(Canvas *canvas) {
    RELEASE(canvas->target);
    RELEASE(canvas->swap_chain);
}

static HRESULT open_canvas_target(Canvas *canvas) {
    ID3D11Texture2D *texture = NULL;
    HRESULT result = IDXGISwapChain_GetBuffer(canvas->swap_chain, 0, &IID_ID3D11Texture2D, (void **)&texture);
    if (SUCCEEDED(result)) result = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)texture, NULL, &canvas->target);
    RELEASE(texture);
    return result;
}

static HRESULT open_canvas(Canvas *canvas, HWND window, UINT width, UINT height) {
    *canvas = (Canvas){.window = window, .width = width, .height = height};
    // The old copy model: it is the one that Windows supports for windows with an opacity.
    DXGI_SWAP_CHAIN_DESC description = {
        .BufferDesc = {.Width = width, .Height = height, .Format = DXGI_FORMAT_B8G8R8A8_UNORM},
        .SampleDesc = {.Count = 1}, .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 1,
        .OutputWindow = window, .Windowed = TRUE, .SwapEffect = DXGI_SWAP_EFFECT_DISCARD,
    };
    IDXGIDevice *dxgi_device = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory *factory = NULL;
    HRESULT result = ID3D11Device_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device);
    if (SUCCEEDED(result)) result = IDXGIDevice_GetAdapter(dxgi_device, &adapter);
    if (SUCCEEDED(result)) result = IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory, (void **)&factory);
    if (SUCCEEDED(result)) result = IDXGIFactory_CreateSwapChain(factory, (IUnknown *)device, &description, &canvas->swap_chain);
    if (SUCCEEDED(result)) result = IDXGIFactory_MakeWindowAssociation(factory, window, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
    if (SUCCEEDED(result)) result = open_canvas_target(canvas);
    RELEASE(factory);
    RELEASE(adapter);
    RELEASE(dxgi_device);
    if (FAILED(result)) {
        log_error("cannot draw in a window", result);
        close_canvas(canvas);
    }
    return result;
}

static HRESULT resize_canvas(Canvas *canvas, UINT width, UINT height) {
    if (canvas->width == width && canvas->height == height) return S_OK;
    ID3D11DeviceContext_ClearState(context);
    RELEASE(canvas->target);
    canvas->width = width;
    canvas->height = height;
    const HRESULT result = IDXGISwapChain_ResizeBuffers(canvas->swap_chain, 0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    return SUCCEEDED(result) ? open_canvas_target(canvas) : result;
}

static double now_seconds(void) {
    LARGE_INTEGER count, frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (double)count.QuadPart / (double)frequency.QuadPart;
}

static uint32_t random_below(uint32_t limit) {
    unsigned value = 0;
    if (rand_s(&value) != 0) value = GetTickCount();
    return value % limit;
}

// One run of an animation. Each one starts at a different time of the animation.
typedef struct { uint32_t animation; double start_time, time_offset; } Picture;

static Picture new_picture(uint32_t animation) {
    return (Picture){.animation = animation, .start_time = now_seconds(), .time_offset = 20 + random_below(600)};
}

static Picture new_full_screen_picture(uint32_t animation) {
    return new_picture(animation == SHUFFLE ? 1 + random_below(ANIMATION_COUNT - 1) : animation);
}

static double seconds_of(Picture picture) { return now_seconds() - picture.start_time; }

// A preview shows all animations one after the other for "shuffle".
static uint32_t preview_animation(Picture picture) {
    if (picture.animation != SHUFFLE) return picture.animation;
    return 1 + (uint32_t)(seconds_of(picture) / PREVIEW_SHUFFLE_SECONDS) % (ANIMATION_COUNT - 1);
}

static bool register_window_class(const wchar_t *name, WNDPROC procedure) {
    const WNDCLASSW window_class = {.lpfnWndProc = procedure, .hInstance = GetModuleHandleW(NULL), .lpszClassName = name};
    if (RegisterClassW(&window_class) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) return true;
    log_error("cannot register a window class", HRESULT_FROM_WIN32(GetLastError()));
    return false;
}

// ---- The screen saver ----

static bool is_close_requested;
static bool is_display_changed;

static LRESULT CALLBACK full_screen_procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
        case WM_SETCURSOR: SetCursor(NULL); return TRUE;
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: is_close_requested = true; return 0;
        case WM_DISPLAYCHANGE: is_display_changed = true; return 0;
        case WM_SYSCOMMAND:
            if ((w & 0xfff0) == SC_SCREENSAVE) return 0;
            break;
    }
    return DefWindowProcW(window, message, w, l);
}

typedef struct { RECT rects[MAX_DISPLAYS]; UINT refresh_rates[MAX_DISPLAYS]; int count; } DisplayList;

static BOOL CALLBACK add_display(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM list_address) {
    (void)dc;
    DisplayList *list = (DisplayList *)list_address;
    if (list->count == MAX_DISPLAYS) return FALSE;
    MONITORINFOEXW information = {.cbSize = sizeof information};
    DEVMODEW mode = {.dmSize = sizeof mode};
    const bool has_mode = GetMonitorInfoW(monitor, (MONITORINFO *)&information) && EnumDisplaySettingsW(information.szDevice, ENUM_CURRENT_SETTINGS, &mode);
    list->rects[list->count] = *rect;
    list->refresh_rates[list->count++] = has_mode && mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 60;
    return TRUE;
}

static DWORD last_input_tick(void) {
    LASTINPUTINFO information = {.cbSize = sizeof information};
    GetLastInputInfo(&information);
    return information.dwTime;
}

static double smooth(double part) {
    part = part < 0 ? 0 : part > 1 ? 1 : part;
    return part * part * (3 - 2 * part);
}

typedef enum { RUN_ENDED, RUN_AGAIN, RUN_FAILED } RunResult;

static void pump_messages(void) {
    MSG message;
    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

// Runs until an input, or until the displays or the GPU change.
static RunResult draw_until_input(Canvas *canvases, const DisplayList *displays, uint32_t requested_animation, uint32_t accent_rgb, Picture *picture) {
    const double shown_time = now_seconds();
    double fade_out_time = 0;  // 0 = no input yet
    DWORD input_tick = last_input_tick();
    // One display sets the speed: 30 frames for each second, or the nearest speed that this display can show.
    UINT sync_interval = (displays->refresh_rates[0] + FRAMES_PER_SECOND / 2) / FRAMES_PER_SECOND;
    sync_interval = sync_interval < 1 ? 1 : sync_interval > 4 ? 4 : sync_interval;
    for (bool is_first_frame = true;; is_first_frame = false) {
        const double frame_time = now_seconds();
        pump_messages();
        if (is_display_changed) return RUN_AGAIN;
        if (frame_time - shown_time < IGNORED_INPUT_SECONDS) input_tick = last_input_tick();
        if (fade_out_time == 0 && (is_close_requested || last_input_tick() != input_tick)) fade_out_time = frame_time;
        if (fade_out_time != 0 && frame_time - fade_out_time >= FADE_OUT_SECONDS) return RUN_ENDED;
        if (seconds_of(*picture) > NEW_PICTURE_SECONDS) *picture = new_full_screen_picture(requested_animation);

        const double opacity = smooth((frame_time - shown_time) / FADE_IN_SECONDS) *
            (fade_out_time == 0 ? 1 : 1 - smooth((frame_time - fade_out_time) / FADE_OUT_SECONDS));
        for (int i = 0; i < displays->count; i++) {
            Canvas *canvas = &canvases[i];
            const AnimationFrame frame = make_frame((float)canvas->width, (float)canvas->height, picture->time_offset + seconds_of(*picture), accent_rgb);
            if (!draw_animation(canvas->target, canvas->width, canvas->height, picture->animation, &frame)) return RUN_FAILED;
            SetLayeredWindowAttributes(canvas->window, 0, (BYTE)(opacity * 255 + 0.5), LWA_ALPHA);
            const HRESULT result = IDXGISwapChain_Present(canvas->swap_chain, i == 0 ? sync_interval : 0, 0);
            if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET) {
                close_gpu();
                return RUN_AGAIN;
            }
            if (FAILED(result)) {
                log_error("cannot show a frame", result);
                return RUN_FAILED;
            }
            if (is_first_frame) ShowWindow(canvas->window, SW_SHOW);
        }
        if (is_first_frame) SetForegroundWindow(canvases[0].window);
        // While a display is off or hidden, Windows does not wait for it.
        const double used_milliseconds = (now_seconds() - frame_time) * 1000;
        if (used_milliseconds < 20) Sleep((DWORD)(FRAME_MILLISECONDS - used_milliseconds));
    }
}

static RunResult run_on_all_displays(uint32_t requested_animation, uint32_t accent_rgb, Picture *picture) {
    DisplayList displays = {0};
    Canvas canvases[MAX_DISPLAYS] = {0};
    is_display_changed = false;
    if (!open_gpu()) return RUN_FAILED;
    EnumDisplayMonitors(NULL, NULL, add_display, (LPARAM)&displays);
    RunResult run_result = displays.count > 0 ? RUN_ENDED : RUN_FAILED;
    for (int i = 0; i < displays.count && run_result == RUN_ENDED; i++) {
        const RECT rect = displays.rects[i];
        const int width = rect.right - rect.left, height = rect.bottom - rect.top;
        HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"ReverieFullScreen", L"Reverie", WS_POPUP,
                                      rect.left, rect.top, width, height, NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (!window) {
            log_error("cannot make a window", HRESULT_FROM_WIN32(GetLastError()));
            run_result = RUN_FAILED;
            break;
        }
        SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA);
        if (FAILED(open_canvas(&canvases[i], window, (UINT)width, (UINT)height))) run_result = RUN_FAILED;
        canvases[i].window = window;
    }
    if (run_result == RUN_ENDED) run_result = draw_until_input(canvases, &displays, requested_animation, accent_rgb, picture);
    for (int i = 0; i < displays.count; i++) {
        close_canvas(&canvases[i]);
        if (canvases[i].window) DestroyWindow(canvases[i].window);
    }
    return run_result;
}

int32_t reverie_run_full_screen(uint32_t animation, uint32_t accent_rgb) {
    if (animation == 0 || animation > SHUFFLE) return 0;
    if (!register_window_class(L"ReverieFullScreen", full_screen_procedure)) return -1;
    is_close_requested = false;
    Picture picture = new_full_screen_picture(animation);
    RunResult result;
    while ((result = run_on_all_displays(animation, accent_rgb, &picture)) == RUN_AGAIN) Sleep(500);  // the change must end first
    close_gpu();
    return result == RUN_ENDED ? 0 : -1;
}

// ---- The previews ----

static Canvas preview;
static Picture preview_picture;
static uint32_t preview_accent_rgb;
static RECT preview_full_rect;     // pixels, in the client area of the parent
static RECT preview_visible_rect;  // the part of it that shows
static float preview_corner_radius;

static void draw_preview(void) {
    if (!preview.target) return;
    AnimationFrame frame = make_frame((float)(preview_full_rect.right - preview_full_rect.left), (float)(preview_full_rect.bottom - preview_full_rect.top),
                                      preview_picture.time_offset + seconds_of(preview_picture), preview_accent_rgb);
    frame.hidden_x = (float)(preview_visible_rect.left - preview_full_rect.left);
    frame.hidden_y = (float)(preview_visible_rect.top - preview_full_rect.top);
    frame.corner_radius = preview_corner_radius;
    for (int i = 0; i < 3; i++) frame.corner_color[i] = (float)(PREVIEW_CORNER_RGB >> (16 - 8 * i) & 0xff) / 255.0f;
    if (draw_animation(preview.target, preview.width, preview.height, preview_animation(preview_picture), &frame)) IDXGISwapChain_Present(preview.swap_chain, 0, 0);
}

static LRESULT CALLBACK preview_procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_TIMER: draw_preview(); return 0;
        case WM_DESTROY:
            if (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

int32_t reverie_run_in_window(uint64_t parent_window, uint32_t animation, uint32_t accent_rgb) {
    HWND parent = (HWND)(uintptr_t)parent_window;
    if (animation == 0 || animation > SHUFFLE) return 0;
    if (!GetClientRect(parent, &preview_full_rect) || IsRectEmpty(&preview_full_rect)) return -1;
    if (!open_gpu() || !register_window_class(L"ReveriePreview", preview_procedure)) return -1;
    preview_visible_rect = preview_full_rect;
    preview_picture = new_picture(animation);
    preview_accent_rgb = accent_rgb;
    HWND window = CreateWindowExW(0, L"ReveriePreview", L"", WS_CHILD | WS_VISIBLE, 0, 0, preview_full_rect.right, preview_full_rect.bottom,
                                  parent, NULL, GetModuleHandleW(NULL), NULL);
    if (!window || FAILED(open_canvas(&preview, window, (UINT)preview_full_rect.right, (UINT)preview_full_rect.bottom))) return -1;
    SetTimer(window, PREVIEW_TIMER, FRAME_MILLISECONDS, NULL);
    MSG message;
    while (GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    close_canvas(&preview);
    close_gpu();
    return 0;
}

static BOOL CALLBACK find_settings_window(HWND window, LPARAM result_address) {
    if (!IsWindowVisible(window) || (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) return TRUE;
    *(HWND *)result_address = window;
    return FALSE;
}

static void move_preview(HWND settings_window) {
    POINT origin = {preview_visible_rect.left, preview_visible_rect.top};
    ClientToScreen(settings_window, &origin);
    SetWindowPos(preview.window, NULL, origin.x, origin.y, (int)preview.width, (int)preview.height, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
}

static void remove_preview(void) {
    close_canvas(&preview);
    if (preview.window) DestroyWindow(preview.window);
    preview = (Canvas){0};
}

// The preview is a separate window, because Blood draws above the child windows of its window. Thus it must follow.
static LRESULT CALLBACK follow_settings_window(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    (void)data;
    const LRESULT result = DefSubclassProc(window, message, w, l);
    if (message == WM_WINDOWPOSCHANGED && preview.window && !IsIconic(window)) move_preview(window);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, follow_settings_window, id);
        preview.window = NULL;  // Windows destroyed it with its owner
        remove_preview();
    }
    return result;
}

void reverie_place_animation_preview(uint32_t animation, uint32_t accent_rgb, float x, float y, float width, float height,
                                     float clip_x, float clip_y, float clip_width, float clip_height) {
    HWND settings_window = NULL;
    EnumThreadWindows(GetCurrentThreadId(), find_settings_window, (LPARAM)&settings_window);
    const float scale = settings_window ? (float)GetDpiForWindow(settings_window) / 96.0f : 1.0f;
    preview_full_rect = (RECT){lroundf(x * scale), lroundf(y * scale), lroundf((x + width) * scale), lroundf((y + height) * scale)};
    const RECT clip = {lroundf(clip_x * scale), lroundf(clip_y * scale), lroundf((clip_x + clip_width) * scale), lroundf((clip_y + clip_height) * scale)};
    const bool is_visible = IntersectRect(&preview_visible_rect, &preview_full_rect, &clip);
    if (!settings_window || animation == 0 || animation > SHUFFLE || !is_visible || !open_gpu()) {
        remove_preview();
        return;
    }
    const UINT visible_width = (UINT)(preview_visible_rect.right - preview_visible_rect.left);
    const UINT visible_height = (UINT)(preview_visible_rect.bottom - preview_visible_rect.top);
    preview_accent_rgb = accent_rgb;
    preview_corner_radius = PREVIEW_CORNER_RADIUS * scale;
    if (!preview.window) {
        if (!register_window_class(L"ReveriePreview", preview_procedure)) return;
        // Clicks and the wheel go through it, thus the settings below it still scroll.
        HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"ReveriePreview", L"", WS_POPUP,
                                      0, 0, (int)visible_width, (int)visible_height, settings_window, NULL, GetModuleHandleW(NULL), NULL);
        if (!window) return;
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
        const HRESULT result = open_canvas(&preview, window, visible_width, visible_height);
        preview.window = window;
        if (FAILED(result)) {
            remove_preview();
            return;
        }
        preview_picture = new_picture(animation);
        SetWindowSubclass(settings_window, follow_settings_window, 1, 0);
        SetTimer(window, PREVIEW_TIMER, FRAME_MILLISECONDS, NULL);
    }
    if (preview_picture.animation != animation) preview_picture.animation = animation;
    const HRESULT result = resize_canvas(&preview, visible_width, visible_height);
    if (FAILED(result)) {
        log_error("cannot change the size of the preview", result);
        remove_preview();
        return;
    }
    move_preview(settings_window);
    draw_preview();
    ShowWindow(preview.window, SW_SHOWNOACTIVATE);
}

// ---- The Windows settings ----

static const wchar_t DESKTOP_KEY[] = L"Control Panel\\Desktop";
static const wchar_t SCREEN_SAVER_VALUE[] = L"SCRNSAVE.EXE";

// The path of `reverie.scr`, which is in the same folder as this program.
static bool screen_saver_path(wchar_t path[MAX_PATH]) {
    const DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return false;
    wchar_t *extension = wcsrchr(path, L'.');
    if (!extension || wcslen(extension) != 4) return false;
    wcscpy_s(extension, 5, L".scr");
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return false;
    // Windows does not start a screen saver that has a space in its path.
    if (wcschr(path, L' ')) {
        wchar_t short_path[MAX_PATH];
        const DWORD short_length = GetShortPathNameW(path, short_path, MAX_PATH);
        if (short_length == 0 || short_length >= MAX_PATH || wcschr(short_path, L' ')) return false;
        wcscpy_s(path, MAX_PATH, short_path);
    }
    return true;
}

int32_t reverie_read_is_screen_saver(void) {
    wchar_t own_path[MAX_PATH], saved_path[MAX_PATH] = L"";
    if (!screen_saver_path(own_path)) return -1;
    DWORD size = sizeof saved_path;
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, DESKTOP_KEY, SCREEN_SAVER_VALUE, RRF_RT_REG_SZ, NULL, saved_path, &size);
    if (status == ERROR_FILE_NOT_FOUND) return 0;
    if (status != ERROR_SUCCESS) return -1;
    BOOL is_active = FALSE;
    if (!SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &is_active, 0)) return -1;
    return is_active && _wcsicmp(own_path, saved_path) == 0;
}

int32_t reverie_write_is_screen_saver(uint32_t is_enabled) {
    if (!is_enabled) {
        // A different screen saver is not ours to remove.
        if (reverie_read_is_screen_saver() != 1) return 0;
        return RegDeleteKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, SCREEN_SAVER_VALUE) == ERROR_SUCCESS ? 0 : -1;
    }
    wchar_t path[MAX_PATH];
    if (!screen_saver_path(path)) return -1;
    const bool has_start_time = RegGetValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"ScreenSaveTimeOut", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
    const DWORD size = (DWORD)((wcslen(path) + 1) * sizeof *path);
    if (RegSetKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, SCREEN_SAVER_VALUE, REG_SZ, path, size) != ERROR_SUCCESS) return -1;
    if (!SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) return -1;
    return has_start_time ? 0 : reverie_write_start_seconds(DEFAULT_START_SECONDS);
}

int32_t reverie_read_start_seconds(void) {
    int seconds = 0;
    return SystemParametersInfoW(SPI_GETSCREENSAVETIMEOUT, 0, &seconds, 0) ? seconds : -1;
}

int32_t reverie_write_start_seconds(uint32_t seconds) {
    return SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, seconds, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) ? 0 : -1;
}

int32_t reverie_start_now(void) {
    wchar_t path[MAX_PATH], command[MAX_PATH + 8];
    const DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return -1;
    swprintf_s(command, MAX_PATH + 8, L"\"%s\" /s", path);
    STARTUPINFOW startup = {.cb = sizeof startup};
    PROCESS_INFORMATION process;
    if (!CreateProcessW(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return -1;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
