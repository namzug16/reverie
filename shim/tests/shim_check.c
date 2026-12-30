// Draws each animation on the GPU and makes sure that it shows a picture and that the picture moves.
// Writes the pictures as BMP files in the folder of the first argument.
#include "../reverie_shim.c"

enum { WIDTH = 1280, HEIGHT = 540, PIXELS = WIDTH * HEIGHT };
static int failure_count;

static void check(const char *name, const char *detail, bool is_good) {
    if (!is_good) failure_count++;
    printf("%s %s %s\n", is_good ? "ok  " : "FAIL", name, detail);
}

static bool read_picture(uint32_t animation, double seconds, uint32_t accent_rgb, uint32_t *pixels) {
    const D3D11_TEXTURE2D_DESC target_description = {
        .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
        .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET,
    };
    D3D11_TEXTURE2D_DESC copy_description = target_description;
    copy_description.BindFlags = 0;
    copy_description.Usage = D3D11_USAGE_STAGING;
    copy_description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *texture = NULL, *copy = NULL;
    ID3D11RenderTargetView *target = NULL;
    D3D11_MAPPED_SUBRESOURCE map;
    const AnimationFrame frame = make_frame(WIDTH, HEIGHT, seconds, accent_rgb);
    bool is_good = SUCCEEDED(ID3D11Device_CreateTexture2D(device, &target_description, NULL, &texture)) &&
        SUCCEEDED(ID3D11Device_CreateTexture2D(device, &copy_description, NULL, &copy)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)texture, NULL, &target)) &&
        draw_animation(target, WIDTH, HEIGHT, animation, &frame);
    if (is_good) {
        ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)copy, (ID3D11Resource *)texture);
        is_good = SUCCEEDED(ID3D11DeviceContext_Map(context, (ID3D11Resource *)copy, 0, D3D11_MAP_READ, 0, &map));
    }
    if (is_good) {
        for (int y = 0; y < HEIGHT; y++) memcpy(pixels + y * WIDTH, (BYTE *)map.pData + y * map.RowPitch, WIDTH * 4);
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)copy, 0);
    }
    RELEASE(target);
    RELEASE(texture);
    RELEASE(copy);
    return is_good;
}

static void save_picture(const char *folder, uint32_t animation, const uint32_t *pixels) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\%02u.bmp", folder, animation);
    const BITMAPINFOHEADER information = {.biSize = sizeof information, .biWidth = WIDTH, .biHeight = -HEIGHT, .biPlanes = 1, .biBitCount = 32};
    const DWORD offset = sizeof(BITMAPFILEHEADER) + sizeof information;
    const BITMAPFILEHEADER header = {.bfType = 0x4d42, .bfSize = offset + PIXELS * 4, .bfOffBits = offset};
    FILE *file = NULL;
    if (fopen_s(&file, path, "wb") != 0) { check("save", path, false); return; }
    fwrite(&header, sizeof header, 1, file);
    fwrite(&information, sizeof information, 1, file);
    fwrite(pixels, 4, PIXELS, file);
    fclose(file);
}

static int channel(uint32_t pixel, int shift) { return (int)(pixel >> shift & 0xff); }

int main(int argument_count, char **arguments) {
    static uint32_t first[PIXELS], second[PIXELS];
    const char *folder = argument_count > 1 ? arguments[1] : ".";
    CreateDirectoryA(folder, NULL);
    check("gpu", "", open_gpu());
    if (failure_count) return 1;
    for (uint32_t animation = 1; animation < ANIMATION_COUNT; animation++) {
        const bool is_drawn = read_picture(animation, 100, 0xdc1f3a, first) && read_picture(animation, 103, 0xdc1f3a, second);
        int brightest = 0;
        double change = 0, red = 0, blue = 0;
        for (int i = 0; is_drawn && i < PIXELS; i++) {
            if (channel(first[i], 16) > brightest) brightest = channel(first[i], 16);
            change += abs(channel(first[i], 16) - channel(second[i], 16));
            red += channel(first[i], 16);
            blue += channel(first[i], 0);
        }
        char detail[128];
        snprintf(detail, sizeof detail, "animation %u: brightest %d, mean red %.1f, mean blue %.1f, mean change %.1f", animation, brightest, red / PIXELS, blue / PIXELS, change / PIXELS);
        // The film grain alone changes a pixel by approximately 3 to 6.
        check("draws", detail, is_drawn && brightest > 100 && red > blue * 1.2 && change / PIXELS > 1);
        if (is_drawn) save_picture(folder, animation, first);
    }
    check("start seconds", "are readable", reverie_read_start_seconds() >= 0);
    close_gpu();
    return failure_count ? 1 : 0;
}