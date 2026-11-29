#include "platform/miyoo/screen_blit.h"

#include <cstring>
#include <vector>

namespace zentris::miyoo {

namespace {

// Widens a channel of `bits` bits to `len` bits.
uint32_t widen(uint32_t v, int bits, int len) {
  if (len <= 0) return 0;
  if (len <= bits) return v >> (bits - len);
  uint32_t out = v << (len - bits);
  out |= v >> (2 * bits - len > 0 ? 2 * bits - len : 0);  // repeat the top bits into the gap
  return out & ((1u << len) - 1);
}

void store(uint8_t* p, uint32_t px, int bytes) {
  if (bytes == 4) {
    std::memcpy(p, &px, 4);
  } else {
    const uint16_t v = static_cast<uint16_t>(px);
    std::memcpy(p, &v, 2);
  }
}

}  // namespace

uint32_t pack(uint16_t rgb565, const PixelFormat& f) {
  const uint32_t r = (rgb565 >> 11) & 31, g = (rgb565 >> 5) & 63, b = rgb565 & 31;
  uint32_t px = widen(r, 5, f.r_len) << f.r_off | widen(g, 6, f.g_len) << f.g_off |
                widen(b, 5, f.b_len) << f.b_off;
  if (f.a_len > 0) px |= ((f.a_len >= 32 ? 0xFFFFFFFFu : (1u << f.a_len) - 1)) << f.a_off;
  return px;
}

Placement place(int screen_w, int screen_h) {
  int scale = screen_w / kScreenW < screen_h / kScreenH ? screen_w / kScreenW : screen_h / kScreenH;
  if (scale < 1) scale = 1;
  Placement p;
  p.scale = scale;
  p.w = kScreenW * scale;
  p.h = kScreenH * scale;
  p.x = screen_w > p.w ? (screen_w - p.w) / 2 : 0;
  p.y = screen_h > p.h ? (screen_h - p.h) / 2 : 0;
  return p;
}

void clear_page(const ScreenPage& page) {
  const uint32_t black = pack(0, page.format);
  for (int y = 0; y < page.height; ++y) {
    uint8_t* row = page.base + static_cast<size_t>(y) * page.stride;
    for (int x = 0; x < page.width; ++x) store(row + x * page.format.bytes, black, page.format.bytes);
  }
}

void draw_frame(const Framebuffer& frame, const ScreenPage& page) {
  const Placement p = place(page.width, page.height);
  const int bytes = page.format.bytes;
  const int out_w = p.w < page.width ? p.w : page.width;
  const int out_h = p.h < page.height ? p.h : page.height;

  // One scaled source row, packed, in screen order (reversed when turned around).
  static std::vector<uint8_t> line;
  line.resize(static_cast<size_t>(out_w) * bytes);

  for (int sy = 0; sy * p.scale < out_h && sy < frame.h; ++sy) {
    const uint16_t* src = frame.px + sy * frame.w;
    for (int x = 0; x < out_w; ++x) {
      const int sx = (page.rotate180 ? out_w - 1 - x : x) / p.scale;
      store(line.data() + x * bytes, pack(src[sx], page.format), bytes);
    }
    for (int k = 0; k < p.scale && sy * p.scale + k < out_h; ++k) {
      const int y = p.y + sy * p.scale + k;  // row on screen, top down
      const int row = page.rotate180 ? page.height - 1 - y : y;
      const int col = page.rotate180 ? page.width - p.x - out_w : p.x;
      std::memcpy(page.base + static_cast<size_t>(row) * page.stride + col * bytes, line.data(),
                  line.size());
    }
  }
}

}  // namespace zentris::miyoo
