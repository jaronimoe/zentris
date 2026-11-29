#pragma once

#include <cstdint>

#include "core/gfx.h"

namespace zentris::miyoo {

// How the framebuffer packs a pixel: bytes per pixel (2 or 4) and each channel's bit
// offset and width, as Linux's fb_var_screeninfo reports them.
struct PixelFormat {
  int bytes = 4;
  int r_off = 16, r_len = 8;
  int g_off = 8, g_len = 8;
  int b_off = 0, b_len = 8;
  int a_off = 24, a_len = 8;  // set to opaque; a_len 0 for none
};

// Packs an RGB565 colour into `format` (the result's low `format.bytes` bytes).
uint32_t pack(uint16_t rgb565, const PixelFormat& format);

// One page of the framebuffer, as the program sees it in memory.
struct ScreenPage {
  uint8_t* base;
  int stride;   // bytes per row
  int width;    // visible pixels
  int height;
  PixelFormat format;
  bool rotate180;  // the panel shows memory upside down: draw the image turned around
};

// Where the 320x240 frame lands: the largest whole-number scale that fits, centred.
// On the v4's 750x560 screen that is 2x (640x480) with 55/40-pixel black bars.
struct Placement {
  int scale, x, y, w, h;  // in screen pixels, before any rotation
};
Placement place(int screen_w, int screen_h);

// Paints the whole page black (the bars around the frame stay as they are afterwards).
void clear_page(const ScreenPage& page);

// Draws `frame` scaled up and centred, turned around if the page says so. Only the
// frame's area is written.
void draw_frame(const Framebuffer& frame, const ScreenPage& page);

}  // namespace zentris::miyoo
