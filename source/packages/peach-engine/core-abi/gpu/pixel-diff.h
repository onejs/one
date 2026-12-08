#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace peach {
struct PixelRect { size_t x, y, width, height; };

// compare four-byte pixels without requiring aligned input. a missing frame is transparent.
inline std::optional<PixelRect> changedPixels(const uint8_t* before, const uint8_t* after,
                                             size_t width, size_t height,
                                             std::optional<PixelRect> region = std::nullopt) {
  const auto area = region.value_or(PixelRect{0, 0, width, height});
  if (area.x == 0 && area.y == 0 && area.width == width && area.height == height &&
      before && !std::memcmp(before, after, width * height * 4)) return std::nullopt;
  size_t x0 = width, x1 = 0, y0 = height, y1 = 0, rowBytes = width * 4;
  std::vector<uint8_t> clear(before ? 0 : rowBytes);
  for (size_t y = area.y; y < area.y + area.height; y++) {
    const uint8_t *a = before ? before + y * rowBytes : clear.data(),
                  *b = after + y * rowBytes;
    if (!std::memcmp(a + area.x * 4, b + area.x * 4, area.width * 4)) continue;
    size_t left = area.x, right = area.x + area.width;
    while (left < right && !std::memcmp(a + left * 4, b + left * 4, 4)) left++;
    while (right > left && !std::memcmp(a + (right - 1) * 4, b + (right - 1) * 4, 4)) right--;
    x0 = std::min(x0, left); x1 = std::max(x1, right);
    y0 = std::min(y0, y); y1 = y + 1;
  }
  return y1 > y0 ? std::optional<PixelRect>({x0, y0, x1 - x0, y1 - y0}) : std::nullopt;
}
// straighten premultiplied bgra while preserving transparent rgb and exact integer rounding.
inline void writeRgba(const uint8_t* bgra, size_t stride, size_t x, size_t y, size_t w, size_t h, uint8_t* d) {
  using PixelQuad = uint32_t __attribute__((vector_size(16)));
  using FloatQuad = float __attribute__((vector_size(16)));
  for (size_t row = 0; row < h; row++) {
    const uint8_t* src = bgra + ((y + row) * stride + x) * 4;
    uint8_t* dst = d + row * w * 4;
    size_t i = 0;
    for (; i + 16 <= w * 4; i += 16) {
      PixelQuad p;
      memcpy(&p, src + i, sizeof p);
      PixelQuad a = p >> 24;
      PixelQuad red = (p >> 16) & 255, green = (p >> 8) & 255, blue = p & 255;
      // straight alpha keeps transparent rgb; opaque bands need only the channel swap.
      if (!((a[0] == 0 || a[0] == 255) && (a[1] == 0 || a[1] == 255) &&
            (a[2] == 0 || a[2] == 255) && (a[3] == 0 || a[3] == 255))) {
        // the bounded integer numerator and byte divisor round exactly through float division.
        FloatQuad divisor = __builtin_convertvector(a + (a == 0 ? PixelQuad{1, 1, 1, 1} : PixelQuad{}), FloatQuad);
        PixelQuad r = __builtin_convertvector(__builtin_convertvector(red * 255 + a / 2, FloatQuad) / divisor, PixelQuad);
        PixelQuad g = __builtin_convertvector(__builtin_convertvector(green * 255 + a / 2, FloatQuad) / divisor, PixelQuad);
        PixelQuad b = __builtin_convertvector(__builtin_convertvector(blue * 255 + a / 2, FloatQuad) / divisor, PixelQuad);
        auto keep = (a == 0) | (a == 255);
        red = keep ? red : (r > 255 ? PixelQuad{255, 255, 255, 255} : r);
        green = keep ? green : (g > 255 ? PixelQuad{255, 255, 255, 255} : g);
        blue = keep ? blue : (b > 255 ? PixelQuad{255, 255, 255, 255} : b);
      }
      PixelQuad out = red | (green << 8) | (blue << 16) | (a << 24);
      memcpy(dst + i, &out, sizeof out);
    }
    for (; i < w * 4; i += 4) {
      unsigned a = src[i + 3];
      if (a == 255 || a == 0) {
        dst[i] = src[i + 2]; dst[i + 1] = src[i + 1]; dst[i + 2] = src[i];
      } else {
        dst[i] = (uint8_t)std::min(255u, (src[i + 2] * 255 + a / 2) / a);
        dst[i + 1] = (uint8_t)std::min(255u, (src[i + 1] * 255 + a / 2) / a);
        dst[i + 2] = (uint8_t)std::min(255u, (src[i] * 255 + a / 2) / a);
      }
      dst[i + 3] = (uint8_t)a;
    }
  }
}

}  // namespace peach
