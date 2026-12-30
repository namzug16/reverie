// Reverie C ABI. Blood declares the same functions in src/os.blood.
// All functions are called on the main thread.
// Animations: 1 = liquid metal, 2 = mesh gradient, 3 = neuro noise, 4 = ink smoke, 5 = halftone, 6 = black hole,
// 7 = ridgelines, 8 = topography, 9 = kaleidoscope, 10 = warp speed, 11 = shuffle. 0 = none.
#pragma once
#include <stdint.h>

// Covers all displays and returns after an input of the user. Result: 0 = success, -1 = error.
int32_t reverie_run_full_screen(uint32_t animation, uint32_t accent_rgb);
// Draws in a window of a different process: the small display in the screen saver dialog of Windows.
// Returns when that window closes. Result: 0 = success, -1 = error.
int32_t reverie_run_in_window(uint64_t parent_window, uint32_t animation, uint32_t accent_rgb);

// Puts the live preview on the settings window. Points, origin at top left of the window.
// Animation 0 or an empty rectangle removes it.
void reverie_place_animation_preview(uint32_t animation, uint32_t accent_rgb, float x, float y, float width, float height,
                                     float clip_x, float clip_y, float clip_width, float clip_height);

// The screen saver of this Windows user. Reads: -1 = error. Writes: 0 = success, -1 = error.
int32_t reverie_read_is_screen_saver(void);  // 1 = Reverie is the screen saver
int32_t reverie_write_is_screen_saver(uint32_t is_enabled);
int32_t reverie_read_start_seconds(void);
int32_t reverie_write_start_seconds(uint32_t seconds);
// Starts this program again, with "/s".
int32_t reverie_start_now(void);
