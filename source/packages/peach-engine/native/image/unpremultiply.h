#pragma once

#include <cstdint>
#include <cstring>

#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

namespace peach::image {

struct ReciprocalTable {
  uint32_t values[256];
  constexpr ReciprocalTable() : values{} {
    values[0] = 65536;
    for (int a = 1; a < 256; ++a) values[a] = static_cast<uint32_t>((65536 + a - 1) / a);
  }
};
inline constexpr ReciprocalTable kReciprocals;

inline void unpremultiplyRgba(uint8_t* bytes, uint32_t byteLength) {
  const uint32_t completePixels = byteLength / 4;
  uint32_t* pixels = reinterpret_cast<uint32_t*>(bytes);
  uint32_t i = 0;
#ifdef __wasm_simd128__
  const v128_t zero = wasm_i32x4_splat(0);
  const v128_t full = wasm_i32x4_splat(255);
  const v128_t alphaMask = wasm_i32x4_splat(static_cast<int32_t>(0xff000000));
  for (; i + 4 <= completePixels; i += 4) {
    v128_t px = wasm_v128_load(pixels + i);
    v128_t alpha = wasm_u32x4_shr(px, 24);
    v128_t simple = wasm_v128_or(wasm_i32x4_eq(alpha, zero), wasm_i32x4_eq(alpha, full));
    v128_t straight = px;
    if (!wasm_i32x4_all_true(simple)) {
      const v128_t half = wasm_u32x4_shr(alpha, 1);
      const v128_t divisor = wasm_f32x4_convert_u32x4(alpha);
      v128_t result = wasm_v128_and(px, alphaMask);
      for (int shift = 0; shift < 24; shift += 8) {
        v128_t ch = wasm_v128_and(wasm_u32x4_shr(px, shift), full);
        v128_t num = wasm_i32x4_add(wasm_i32x4_mul(ch, full), half);
        v128_t q = wasm_u32x4_trunc_sat_f32x4(
            wasm_f32x4_div(wasm_f32x4_convert_u32x4(num), divisor));
        ch = wasm_u32x4_min(full, q);
        result = wasm_v128_or(result, wasm_i32x4_shl(ch, shift));
      }
      straight = wasm_v128_bitselect(px, result, simple);
    }
    straight = wasm_v128_bitselect(zero, straight, wasm_i32x4_eq(alpha, zero));
    wasm_v128_store(pixels + i, straight);
  }
#endif
  for (; i < completePixels; ++i) {
    uint32_t p = pixels[i];
    const uint32_t a = p >> 24;
    if (a == 0) {
      pixels[i] = 0;
      continue;
    }
    if (a != 255) {
      uint32_t result = p & 0xff000000u;
      for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t num = ((p >> shift) & 255u) * 255u + (a >> 1);
        uint32_t ch = (num * kReciprocals.values[a]) >> 16;
        if (ch * a > num) --ch;
        result |= (ch > 255u ? 255u : ch) << shift;
      }
      pixels[i] = result;
    }
  }
  const uint32_t completeBytes = completePixels * 4;
  if (completeBytes < byteLength) {
    std::memset(bytes + completeBytes, 0, byteLength - completeBytes);
  }
}

}  // namespace peach::image
