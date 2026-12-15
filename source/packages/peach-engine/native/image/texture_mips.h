#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace peach::image {

// the bytes of a straight rgba8 image's levels below level 0
inline size_t textureMipsLength(int width, int height) {
  size_t length = 0;
  for (int w = width, h = height; w > 1 || h > 1;) {
    w = std::max(1, w / 2);
    h = std::max(1, h / 2);
    length += size_t(w) * h * 4;
  }
  return length;
}

inline size_t rgbaTextureBytes(int width, int height, bool mipmapped) {
  return size_t(width) * height * 4 + (mipmapped ? textureMipsLength(width, height) : 0);
}

// those levels in upload order into out. the 2x2 box rounds ties up and drops odd edges.
inline void textureMips(const uint8_t* pixels, int width, int height, uint8_t* out) {
  while (width > 1 || height > 1) {
    const int w = std::max(1, width / 2), h = std::max(1, height / 2);
    const size_t stride = size_t(width) * 4;
    const size_t right = width == 1 ? 0 : 4;
    const uint8_t* next = out;
    for (int y = 0; y < h; ++y) {
      const uint8_t* a = pixels + 2 * y * stride;
      const uint8_t* b = height == 1 ? a : a + stride;
      for (int x = 0; x < w; ++x) {
        const size_t left = size_t(x) * 8;
        for (int c = 0; c < 4; ++c) {
          const size_t i = left + c;
          *out++ = uint8_t((a[i] + a[i + right] + b[i] + b[i + right] + 2) >> 2);
        }
      }
    }
    pixels = next;
    width = w;
    height = h;
  }
}

}  // namespace peach::image
