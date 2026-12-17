#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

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
      int x = 0;
      // widen before summing so all four samples round only once.
      using Row = uint8_t __attribute__((vector_size(16)));
      using Pair = uint8_t __attribute__((vector_size(8)));
      using Sum = uint16_t __attribute__((vector_size(16)));
      const auto pairs = [](const uint8_t* row) {
        Row p;
        std::memcpy(&p, row, sizeof(p));
        return __builtin_convertvector(__builtin_shufflevector(p, p, 0, 1, 2, 3, 8, 9, 10, 11), Sum) +
               __builtin_convertvector(__builtin_shufflevector(p, p, 4, 5, 6, 7, 12, 13, 14, 15), Sum);
      };
      for (; x + 2 <= w; x += 2) {
        const Sum sum = pairs(a + x * 8) + pairs(b + x * 8);
        const Pair rgba = __builtin_convertvector((sum + 2) >> 2, Pair);
        std::memcpy(out, &rgba, sizeof(rgba));
        out += sizeof(rgba);
      }
      for (; x < w; ++x) {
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
