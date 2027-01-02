#pragma once

#if !defined(__wasm_simd128__)
#error "web only: the native Skia archive key does not read this folder"
#endif

#include <wasm_simd128.h>
#include <cstdint>
#include <cstring>
#include <optional>

#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/private/SkAttributes.h"
#include "src/core/SkMask.h"

namespace {
// fuse the highp load, premultiply, coverage lerp, unpremultiply and store.
void blitSolidA8(const SkPixmap& dst, const SkMask& mask, const SkIRect& clip,
                 const SkColor4f& color) {
    constexpr float kByteScale = 1.0f / 255.0f;
    const auto unit = wasm_f32x4_splat(kByteScale);
    const auto full = wasm_f32x4_splat(1.0f);
    const auto byteMask = wasm_i32x4_splat(255);
    const auto fromByte = [&](v128_t bytes) {
        return wasm_f32x4_mul(wasm_f32x4_convert_u32x4(bytes), unit);
    };
    const auto toByte = [&](v128_t value) {
        return wasm_u32x4_trunc_sat_f32x4(
                wasm_f32x4_nearest(wasm_f32x4_min(wasm_f32x4_splat(255.0f),
                        wasm_f32x4_mul(value, wasm_f32x4_splat(255.0f)))));
    };
    for (int y = clip.top(); y < clip.bottom(); ++y) {
        auto* pixel = dst.writable_addr32(clip.left(), y);
        const auto* coverage = mask.getAddr8(clip.left(), y);
        int remaining = clip.width();
        while (remaining > 0) {
            v128_t pixels, masks;
            if (remaining >= 4) {
                pixels = wasm_v128_load(pixel);
                uint32_t packedMasks;
                memcpy(&packedMasks, coverage, sizeof(packedMasks));
                masks = wasm_u32x4_extend_low_u16x8(
                        wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat(packedMasks)));
            } else {
                alignas(16) uint32_t tail[4]{};
                uint32_t packedMasks = 0;
                memcpy(tail, pixel, remaining * sizeof(uint32_t));
                memcpy(&packedMasks, coverage, remaining);
                pixels = wasm_v128_load(tail);
                masks = wasm_u32x4_extend_low_u16x8(
                        wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat(packedMasks)));
            }
            const auto opacity = fromByte(wasm_u32x4_shr(pixels, 24));
            const auto weight = fromByte(masks);
            const auto lerp = [&](v128_t from, v128_t to) {
                return wasm_f32x4_add(wasm_f32x4_mul(wasm_f32x4_sub(to, from), weight), from);
            };
            const auto alpha = lerp(opacity, full);
            const auto inverse = wasm_v128_and(wasm_f32x4_div(full, alpha),
                                                wasm_f32x4_gt(alpha, wasm_f32x4_splat(0)));
            const auto channel = [&](int shift, float src) {
                const auto value = fromByte(wasm_v128_and(wasm_u32x4_shr(pixels, shift), byteMask));
                return wasm_i32x4_shl(toByte(wasm_f32x4_mul(
                        lerp(wasm_f32x4_mul(value, opacity), wasm_f32x4_splat(src)), inverse)), shift);
            };
            const auto result = wasm_v128_or(
                    wasm_v128_or(channel(0, color.fR), channel(8, color.fG)),
                    wasm_v128_or(channel(16, color.fB), wasm_i32x4_shl(toByte(alpha), 24)));
            if (remaining >= 4) {
                wasm_v128_store(pixel, result);
                pixel += 4;
                coverage += 4;
            } else {
                alignas(16) uint32_t tail[4];
                wasm_v128_store(tail, result);
                memcpy(pixel, tail, remaining * sizeof(uint32_t));
            }
            remaining -= 4;
        }
    }
}

// perf: extend SIMD128 solid A8 glyph mask blitting to premultiplied RGBA8888/BGRA8888
// (iOS CGBitmapContext / RCTTextView / walk_text), bypassing portable::start_pipeline
// (~11.4 ms self time across 10 Joplin nav taps).
void blitSolidA8Premul(const SkPixmap& dst, const SkMask& mask, const SkIRect& clip,
                       const SkColor4f& color, bool bgra, bool isSrc) {
    constexpr float kByteScale = 1.0f / 255.0f;
    const auto unit = wasm_f32x4_splat(kByteScale);
    const auto full = wasm_f32x4_splat(1.0f);
    const auto scale255 = wasm_f32x4_splat(255.0f);
    const auto byteMask = wasm_i32x4_splat(255);
    const auto c0 = wasm_f32x4_splat(bgra ? color.fB : color.fR);
    const auto c1 = wasm_f32x4_splat(color.fG);
    const auto c2 = wasm_f32x4_splat(bgra ? color.fR : color.fB);
    const auto c3 = wasm_f32x4_splat(color.fA);
    const auto fromByte = [&](v128_t bytes) {
        return wasm_f32x4_mul(wasm_f32x4_convert_u32x4(bytes), unit);
    };
    const auto toByte = [&](v128_t value) {
        return wasm_u32x4_trunc_sat_f32x4(
                wasm_f32x4_add(wasm_f32x4_min(scale255, wasm_f32x4_mul(value, scale255)),
                               wasm_f32x4_splat(0.5f)));
    };
    const auto blendQuad = [&](v128_t pixels, uint32_t packedMasks) -> v128_t {
        const auto masks = wasm_u32x4_extend_low_u16x8(
                wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat(packedMasks)));
        const auto weight = fromByte(masks);
        if (!wasm_v128_any_true(pixels)) {
            const auto r = toByte(wasm_f32x4_mul(c0, weight));
            const auto g = wasm_i32x4_shl(toByte(wasm_f32x4_mul(c1, weight)), 8);
            const auto b = wasm_i32x4_shl(toByte(wasm_f32x4_mul(c2, weight)), 16);
            const auto a = wasm_i32x4_shl(toByte(wasm_f32x4_mul(c3, weight)), 24);
            return wasm_v128_or(wasm_v128_or(r, g), wasm_v128_or(b, a));
        }
        const auto d0 = fromByte(wasm_v128_and(pixels, byteMask));
        const auto d1 = fromByte(wasm_v128_and(wasm_u32x4_shr(pixels, 8), byteMask));
        const auto d2 = fromByte(wasm_v128_and(wasm_u32x4_shr(pixels, 16), byteMask));
        const auto d3 = fromByte(wasm_u32x4_shr(pixels, 24));
        v128_t o0, o1, o2, o3;
        if (isSrc) {
            o0 = wasm_f32x4_add(wasm_f32x4_mul(wasm_f32x4_sub(c0, d0), weight), d0);
            o1 = wasm_f32x4_add(wasm_f32x4_mul(wasm_f32x4_sub(c1, d1), weight), d1);
            o2 = wasm_f32x4_add(wasm_f32x4_mul(wasm_f32x4_sub(c2, d2), weight), d2);
            o3 = wasm_f32x4_add(wasm_f32x4_mul(wasm_f32x4_sub(c3, d3), weight), d3);
        } else {
            const auto s0 = wasm_f32x4_mul(c0, weight);
            const auto s1 = wasm_f32x4_mul(c1, weight);
            const auto s2 = wasm_f32x4_mul(c2, weight);
            const auto s3 = wasm_f32x4_mul(c3, weight);
            const auto invSa = wasm_f32x4_sub(full, s3);
            o0 = wasm_f32x4_add(s0, wasm_f32x4_mul(d0, invSa));
            o1 = wasm_f32x4_add(s1, wasm_f32x4_mul(d1, invSa));
            o2 = wasm_f32x4_add(s2, wasm_f32x4_mul(d2, invSa));
            o3 = wasm_f32x4_add(s3, wasm_f32x4_mul(d3, invSa));
        }
        return wasm_v128_or(
                wasm_v128_or(toByte(o0), wasm_i32x4_shl(toByte(o1), 8)),
                wasm_v128_or(wasm_i32x4_shl(toByte(o2), 16), wasm_i32x4_shl(toByte(o3), 24)));
    };
    for (int y = clip.top(); y < clip.bottom(); ++y) {
        auto* pixel = dst.writable_addr32(clip.left(), y);
        const auto* coverage = mask.getAddr8(clip.left(), y);
        int remaining = clip.width();
        while (remaining >= 4) {
            uint32_t packedMasks;
            memcpy(&packedMasks, coverage, sizeof(packedMasks));
            if (packedMasks != 0) {
                wasm_v128_store(pixel, blendQuad(wasm_v128_load(pixel), packedMasks));
            }
            pixel += 4;
            coverage += 4;
            remaining -= 4;
        }
        if (remaining > 0) {
            uint32_t packedMasks = 0;
            memcpy(&packedMasks, coverage, remaining);
            if (packedMasks != 0) {
                alignas(16) uint32_t tail[4]{};
                memcpy(tail, pixel, remaining * sizeof(uint32_t));
                wasm_v128_store(tail, blendQuad(wasm_v128_load(tail), packedMasks));
                memcpy(pixel, tail, remaining * sizeof(uint32_t));
            }
        }
    }
}

struct SolidMaskFastPath {
    SkColor4f color;
    bool premul;
    bool bgra;
    bool isSrc;
};

// a macro, because a function here changes the web build's stack layout.
#define SK_SET_WASM_SOLID_MASK(solidMask, dst, paint, color, isOpaque) \
    const bool isSrcOrSrcOver = paint.isSrcOver() || paint.asBlendMode() == SkBlendMode::kSrc; \
    if (isOpaque && isSrcOrSrcOver && \
        dst.colorType() == kRGBA_8888_SkColorType && dst.alphaType() == kUnpremul_SkAlphaType) { \
        solidMask = SolidMaskFastPath{color, false, false, true}; \
    } else if (isSrcOrSrcOver && \
        (dst.colorType() == kRGBA_8888_SkColorType || dst.colorType() == kBGRA_8888_SkColorType) && \
        dst.alphaType() == kPremul_SkAlphaType) { \
        const bool isSrc = paint.asBlendMode() == SkBlendMode::kSrc || isOpaque; \
        solidMask = SolidMaskFastPath{color, true, dst.colorType() == kBGRA_8888_SkColorType, isSrc}; \
    }

SK_ALWAYS_INLINE void blitSolidMask(const SkPixmap& dst, const SkMask& mask, const SkIRect& clip,
                                    const SolidMaskFastPath& path) {
    if (path.premul) {
        blitSolidA8Premul(dst, mask, clip, path.color, path.bgra, path.isSrc);
    } else {
        blitSolidA8(dst, mask, clip, path.color);
    }
}
}  // namespace
