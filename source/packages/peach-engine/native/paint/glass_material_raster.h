#ifndef PEACH_PAINT_GLASS_MATERIAL_RASTER_H_
#define PEACH_PAINT_GLASS_MATERIAL_RASTER_H_

#if !defined(SK_GRAPHITE) && !defined(PEACH_NO_CPU_GLASS_RASTER)
#define PEACH_CPU_GLASS_RASTER 1

// cpu raster fast paths for the iOS 27 liquid glass shaders in glass_material.h.
// evaluates the exact same math as kCapture, kDownsample, kVariableBlurBody,
// kMaterialBody, kFusedMaterialBody, kTint, kHighlight, kInteractionGlow and
// kVibrant directly in compiled c++ against raster SkPixmaps, avoiding skia's
// SkRasterPipeline bytecode interpreter on headless/cpu surfaces.

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTileMode.h"
#include "src/core/SkCanvasPriv.h"
#include "src/core/SkDevice.h"
#include "src/core/SkVx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace peach_uikit_glass {
namespace raster_eval {

#if defined(__GNUC__) || defined(__clang__)
#define PEACH_RASTER_INLINE inline __attribute__((always_inline))
#else
#define PEACH_RASTER_INLINE inline
#endif

struct Vec2 {
    float x, y;
};
struct Vec3 {
    float x, y, z;
};
struct Vec4 {
    float x, y, z, w;
};

static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float mixf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline Vec3 mix3(Vec3 a, Vec3 b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

static inline Vec4 mix4(Vec4 a, Vec4 b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t};
}

static inline Vec4 add4(Vec4 a, Vec4 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}

static inline Vec4 scale4(Vec4 a, float s) {
    return {a.x * s, a.y * s, a.z * s, a.w * s};
}

static inline Vec3 mat3Mul(const float* m, Vec3 c) {
    // column-major sksl float3x3
    return {m[0] * c.x + m[3] * c.y + m[6] * c.z, m[1] * c.x + m[4] * c.y + m[7] * c.z,
            m[2] * c.x + m[5] * c.y + m[8] * c.z};
}

static inline Vec3 straight(Vec4 c) {
    float inv = 1.0f / std::max(c.w, 1e-6f);
    return {c.x * inv, c.y * inv, c.z * inv};
}

static inline uint32_t packRGBA(float r, float g, float b, float a) {
    auto u8 = [](float v) -> uint32_t {
        if (!(v > 0.0f)) return 0u;
        if (v >= 1.0f) return 255u;
        return static_cast<uint32_t>(v * 255.0f + 0.5f);
    };
    return u8(r) | (u8(g) << 8) | (u8(b) << 16) | (u8(a) << 24);
}

static inline Vec4 unpackRGBA(uint32_t p) {
    constexpr float kInv = 1.0f / 255.0f;
    return {static_cast<float>(p & 0xFFu) * kInv, static_cast<float>((p >> 8) & 0xFFu) * kInv,
            static_cast<float>((p >> 16) & 0xFFu) * kInv,
            static_cast<float>((p >> 24) & 0xFFu) * kInv};
}

static inline bool isRgba8PremulSrgb(const SkImageInfo& info) {
    if (info.colorType() != kRGBA_8888_SkColorType || info.alphaType() != kPremul_SkAlphaType)
        return false;
    const SkColorSpace* cs = info.colorSpace();
    return !cs || cs->isSRGB();
}

static inline bool peekRgba8(const SkImage* img, SkPixmap& pm) {
    return img && img->peekPixels(&pm) && isRgba8PremulSrgb(pm.info()) && pm.width() > 0 &&
           pm.height() > 0;
}

struct PixmapView {
    const uint32_t* base = nullptr;
    int width = 0;
    int height = 0;
    int stride = 0;  // in uint32_t pixels

    bool init(const SkPixmap& pm) {
        if (!isRgba8PremulSrgb(pm.info()) || pm.width() <= 0 || pm.height() <= 0 ||
            (pm.rowBytes() & 3u) != 0)
            return false;
        base = static_cast<const uint32_t*>(pm.addr());
        width = pm.width();
        height = pm.height();
        stride = static_cast<int>(pm.rowBytes() >> 2);
        return base != nullptr;
    }

    PEACH_RASTER_INLINE Vec4 sampleNearestClamp(float cx, float cy) const {
        const float fx = clampf(cx, 0.0f, static_cast<float>(width - 1));
        const float fy = clampf(cy, 0.0f, static_cast<float>(height - 1));
        return unpackRGBA(base[static_cast<int>(fy) * stride + static_cast<int>(fx)]);
    }

    PEACH_RASTER_INLINE Vec4 sampleLinearClamp(float cx, float cy) const {
        const float fx = clampf(cx - 0.5f, 0.0f, static_cast<float>(width - 1));
        const float fy = clampf(cy - 0.5f, 0.0f, static_cast<float>(height - 1));
        const int ix0 = static_cast<int>(fx);
        const int iy0 = static_cast<int>(fy);
        const int ix1 = ix0 + 1 < width ? ix0 + 1 : ix0;
        const int iy1 = iy0 + 1 < height ? iy0 + 1 : iy0;
        const float tx = fx - static_cast<float>(ix0);
        const float ty = fy - static_cast<float>(iy0);
        const uint32_t* row0 = base + iy0 * stride;
        const uint32_t* row1 = base + iy1 * stride;
        const uint32_t p00 = row0[ix0];
        const uint32_t p10 = row0[ix1];
        const uint32_t p01 = row1[ix0];
        const uint32_t p11 = row1[ix1];
        constexpr float kInv = 1.0f / 255.0f;
        const float w00 = (1.0f - tx) * (1.0f - ty) * kInv;
        const float w10 = tx * (1.0f - ty) * kInv;
        const float w01 = (1.0f - tx) * ty * kInv;
        const float w11 = tx * ty * kInv;
        return {
                static_cast<float>(p00 & 0xFFu) * w00 + static_cast<float>(p10 & 0xFFu) * w10 +
                        static_cast<float>(p01 & 0xFFu) * w01 + static_cast<float>(p11 & 0xFFu) * w11,
                static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                        static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                        static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                        static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                        static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                        static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                        static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                static_cast<float>(p00 >> 24) * w00 + static_cast<float>(p10 >> 24) * w10 +
                        static_cast<float>(p01 >> 24) * w01 + static_cast<float>(p11 >> 24) * w11,
        };
    }

    PEACH_RASTER_INLINE Vec4 sampleLinearDecal(float cx, float cy) const {
        const float fx = cx - 0.5f;
        const float fy = cy - 0.5f;
        const int x0 = static_cast<int>(std::floor(fx));
        const int y0 = static_cast<int>(std::floor(fy));
        const float tx = fx - static_cast<float>(x0);
        const float ty = fy - static_cast<float>(y0);
        constexpr float kInv = 1.0f / 255.0f;
        const float w00 = (1.0f - tx) * (1.0f - ty) * kInv;
        const float w10 = tx * (1.0f - ty) * kInv;
        const float w01 = (1.0f - tx) * ty * kInv;
        const float w11 = tx * ty * kInv;
        if (x0 >= 0 && x0 + 1 < width && y0 >= 0 && y0 + 1 < height) {
            const uint32_t* row0 = base + y0 * stride;
            const uint32_t* row1 = row0 + stride;
            const uint32_t p00 = row0[x0];
            const uint32_t p10 = row0[x0 + 1];
            const uint32_t p01 = row1[x0];
            const uint32_t p11 = row1[x0 + 1];
            return {
                    static_cast<float>(p00 & 0xFFu) * w00 + static_cast<float>(p10 & 0xFFu) * w10 +
                            static_cast<float>(p01 & 0xFFu) * w01 +
                            static_cast<float>(p11 & 0xFFu) * w11,
                    static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                            static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                            static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                            static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                    static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                            static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                            static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                            static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                    static_cast<float>(p00 >> 24) * w00 + static_cast<float>(p10 >> 24) * w10 +
                            static_cast<float>(p01 >> 24) * w01 +
                            static_cast<float>(p11 >> 24) * w11,
            };
        }
        if (x0 + 1 < 0 || x0 >= width || y0 + 1 < 0 || y0 >= height) return {0, 0, 0, 0};
        const bool inX0 = x0 >= 0 && x0 < width;
        const bool inX1 = (x0 + 1) >= 0 && (x0 + 1) < width;
        const bool inY0 = y0 >= 0 && y0 < height;
        const bool inY1 = (y0 + 1) >= 0 && (y0 + 1) < height;
        const uint32_t p00 = (inX0 && inY0) ? base[y0 * stride + x0] : 0u;
        const uint32_t p10 = (inX1 && inY0) ? base[y0 * stride + (x0 + 1)] : 0u;
        const uint32_t p01 = (inX0 && inY1) ? base[(y0 + 1) * stride + x0] : 0u;
        const uint32_t p11 = (inX1 && inY1) ? base[(y0 + 1) * stride + (x0 + 1)] : 0u;
        return {
                static_cast<float>(p00 & 0xFFu) * w00 + static_cast<float>(p10 & 0xFFu) * w10 +
                        static_cast<float>(p01 & 0xFFu) * w01 + static_cast<float>(p11 & 0xFFu) * w11,
                static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                        static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                        static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                        static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                        static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                        static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                        static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                static_cast<float>(p00 >> 24) * w00 + static_cast<float>(p10 >> 24) * w10 +
                        static_cast<float>(p01 >> 24) * w01 + static_cast<float>(p11 >> 24) * w11,
        };
    }

    inline Vec4 sampleLinear(float cx, float cy, bool decal) const {
        return decal ? sampleLinearDecal(cx, cy) : sampleLinearClamp(cx, cy);
    }
};

// exact IEEE-754 float32 -> half-precision rounding matching continuous_shape.h `toHalf`.
static inline float toHalf(float v) {
    const float a = std::fabs(v);
    if (a < 6.1e-5f) return 0.0f;
    uint32_t bits;
    std::memcpy(&bits, &a, sizeof(bits));
    bits = (bits + 0x00001000u) & 0xFFFFE000u;
    float r;
    std::memcpy(&r, &bits, sizeof(r));
    return v < 0.0f ? -r : r;
}

struct ContinuousShape {
    float hx = 0, hy = 0, radius = 0;
    float csx = 1, csy = 1;
    float rs = 0, invRs = 0, rm = 0;
    float interiorOffset = 0;

    void init(float halfX, float halfY, float r) {
        hx = halfX;
        hy = halfY;
        radius = r;
        if (r > 0.0f) {
            const float invR = 1.0f / r;
            csx = clampf(1.891557216644287f * (1.5286649465560913f - halfX * invR), 0.0f, 1.0f);
            csy = clampf(1.891557216644287f * (1.5286649465560913f - halfY * invR), 0.0f, 1.0f);
            rs = r * 1.5286649465560913f;
            invRs = 1.0f / rs;
            rm = rs + (r - rs) * std::max(csx, csy);
            interiorOffset = rs * toHalf(0.3458344340324402f * csy - 1.0f);
        }
    }

    PEACH_RASTER_INLINE Vec3 eval(float px, float py) const {
        const float apx = std::fabs(px);
        const float apy = std::fabs(py);
        const float sgx = px < 0.0f ? -1.0f : 1.0f;
        const float sgy = py < 0.0f ? -1.0f : 1.0f;
        if (radius <= 0.0f) {
            const float ddx = apx - hx;
            const float ddy = apy - hy;
            if (ddx > ddy) return {ddx, sgx, 0.0f};
            return {ddy, 0.0f, sgy};
        }
        const float qx = apx - hx + rm;
        const float qy = apy - hy + rm;
        const float ux = std::max(0.0f, (apx - hx + rs) * invRs);
        const float uy = std::max(0.0f, (apy - hy + rs) * invRs);
        if (ux == 0.0f && uy == 0.0f) {
            const float d = std::min(std::max(qx, qy), 0.0f) + interiorOffset;
            if (qx > qy) return {d, sgx, 0.0f};
            return {d, 0.0f, sgy};
        }
        const float L = std::sqrt(ux * ux + uy * uy);
        const float mx = std::max(ux, uy);
        const float mn = std::min(ux, uy);
        const float t = mx == 0.0f ? 0.0f : clampf(mn / mx, 0.0f, 1.0f);
        float f = L;
        if (t > 0.0f) {
            const float poly =
                    (((-0.9260540008544922f * t + 3.1560099124908447f) * t - 3.6412200927734375f) *
                             t +
                     1.268030047416687f) *
                            t +
                    0.2685309946537018f;
            const float cl = L < 1.0f ? L : 1.0f;
            f = (L + 1.0f) - 1.0f / (1.0f - t * t * cl * poly);
        }
        const float gx = std::max(0.0f, ux * 1.5286649f - 0.528665f);
        const float gy = std::max(0.0f, uy * 1.5286649f - 0.528665f);
        const float g = std::sqrt(gx * gx + gy * gy) * 0.6541655659675598f + 0.3458344340324402f;
        const float a = f + (g - f) * csx;
        const float b = f + (g - f) * csy;
        const float sgn = uy > ux ? 1.0f : -1.0f;
        const float w = clampf(0.5f - sgn + sgn * t, 0.0f, 1.0f);
        const float d = std::min(std::max(qx, qy), 0.0f) + rs * toHalf(a + (b - a) * w - 1.0f);
        const float mqx = qx > 0.0f ? qx : 0.0f;
        const float mqy = qy > 0.0f ? qy : 0.0f;
        const float ln2 = mqx * mqx + mqy * mqy;
        float nx, ny;
        if (ln2 > 0.0f) {
            const float invLn = 1.0f / std::sqrt(ln2);
            nx = mqx * invLn;
            ny = mqy * invLn;
        } else if (qx > qy) {
            nx = 1.0f;
            ny = 0.0f;
        } else {
            nx = 0.0f;
            ny = 1.0f;
        }
        return {d, nx * sgx, ny * sgy};
    }
};

struct ShapeEvaluator {
    enum class Kind { single, corners, group };
    Kind kind = Kind::single;
    float centerX = 0, centerY = 0;
    ContinuousShape single;
    ContinuousShape corners[4];  // TL, TR, BR, BL matching cornerRadii.xy / .wz
    int groupCount = 0;
    float groupSpacing = 0;
    int groupOwner = 0;
    struct Member {
        float cx, cy;
        bool folded;
        ContinuousShape shape;
    };
    Member group[9];
    SkPixmap field;
    SkMatrix toField;

    bool setField(const SkShader& shader) {
        SkMatrix local;
        const auto* image = shader.isAImage(&local, nullptr);
        return image && image->peekPixels(&field) && field.colorType() == kRGBA_F16_SkColorType &&
               local.invert(&toField);
    }

    // sample the same filtered union as bodyField, including transparent taps outside the image.
    Vec3 sampleField(float px, float py) const {
        const auto p = toField.mapPointAffine({px, py});
        const float x = p.x() - 0.5f, y = p.y() - 0.5f;
        const int left = std::floor(x), top = std::floor(y);
        const float u = x - left, v = y - top;
        const auto tap = [&](int i, int j) -> skvx::float4 {
            if (!field.bounds().contains(i, j)) return 0.0f;
            return skvx::from_half(skvx::half4::Load(field.addr(i, j)));
        };
        const auto value = tap(left, top) * ((1 - u) * (1 - v)) + tap(left + 1, top) * (u * (1 - v)) +
                           tap(left, top + 1) * ((1 - u) * v) + tap(left + 1, top + 1) * (u * v);
        if (value[3] < 0.5f) return {10000, 1, 0};
        const float mag = std::max(std::sqrt(value[1] * value[1] + value[2] * value[2]), 1e-6f);
        return {value[0] / value[3], value[1] / mag, value[2] / mag};
    }

    void initSingle(float cx, float cy, float hx, float hy, float r) {
        kind = Kind::single;
        centerX = cx;
        centerY = cy;
        single.init(hx, hy, r);
    }

    void initCorners(float cx, float cy, float hx, float hy, const float* radii) {
        kind = Kind::corners;
        centerX = cx;
        centerY = cy;
        // kCornerSdf: p.y < 0 ? cornerRadii.xy : cornerRadii.wz; p.x < 0 ? pair.x : pair.y
        corners[0].init(hx, hy, radii[0]);  // y < 0, x < 0
        corners[1].init(hx, hy, radii[1]);  // y < 0, x >= 0
        corners[2].init(hx, hy, radii[3]);  // y >= 0, x < 0  (w)
        corners[3].init(hx, hy, radii[2]);  // y >= 0, x >= 0 (z)
    }

    void initGroup(float cx, float cy, int count, float spacing, int owner,
                   const float* groupRect, const float* groupInfo) {
        kind = Kind::group;
        centerX = cx;
        centerY = cy;
        groupCount = std::min(count, 9);
        groupSpacing = spacing;
        groupOwner = owner;
        for (int i = 0; i < groupCount; ++i) {
            group[i].cx = groupRect[i * 4 + 0];
            group[i].cy = groupRect[i * 4 + 1];
            group[i].folded = groupInfo[i * 2 + 1] >= 0.5f;
            group[i].shape.init(groupRect[i * 4 + 2], groupRect[i * 4 + 3], groupInfo[i * 2 + 0]);
        }
    }

    inline Vec4 evalGroup(float px, float py) const {
        float distance = 0.0f;
        float gx = 0.0f, gy = 0.0f;
        float nearest = 1e30f;
        int owner = -1;
        for (int i = 0; i < groupCount; ++i) {
            const Member& m = group[i];
            const Vec3 mem = m.shape.eval(px - m.cx, py - m.cy);
            if (!m.folded && mem.x < nearest) {
                nearest = mem.x;
                owner = i;
            }
            if (field.addr()) continue;
            if (i == 0) {
                distance = mem.x;
                gx = mem.y;
                gy = mem.z;
            } else {
                const float gLen = std::max(std::sqrt(gx * gx + gy * gy), 0.0001f);
                const float nx = gx / gLen;
                const float ny = gy / gLen;
                const float blend = groupSpacing * (1.0f - (nx * mem.y + ny * mem.z)) * 0.5f;
                const float t = clampf(
                        0.5f + 0.5f * (mem.x - distance) / std::max(blend, 0.0001f), 0.0f, 1.0f);
                distance = mixf(mem.x, distance, t) - blend * t * (1.0f - t);
                gx = mixf(mem.y, gx, t);
                gy = mixf(mem.z, gy, t);
            }
        }
        if (field.addr()) {
            const auto s = sampleField(px, py);
            return {s.x, s.y, s.z, owner == groupOwner ? 1.0f : 0.0f};
        }
        const float mag = std::max(std::sqrt(gx * gx + gy * gy), 0.05f);
        const float invMag = 1.0f / mag;
        return {distance * invMag, gx * invMag, gy * invMag, owner == groupOwner ? 1.0f : 0.0f};
    }

    Vec4 eval(float px, float py) const {
        if (kind == Kind::group) return evalGroup(px, py);
        const Vec3 s = evalLocal(px - centerX, py - centerY);
        return {s.x, s.y, s.z, 1};
    }

    // evaluates shapeSdf(q) where q = p - center
    inline Vec3 evalLocal(float qx, float qy) const {
        if (kind == Kind::single) return single.eval(qx, qy);
        if (kind == Kind::corners) {
            const int idx = (qy < 0.0f ? 0 : 2) + (qx < 0.0f ? 0 : 1);
            return corners[idx].eval(qx, qy);
        }
        if (field.addr()) return sampleField(qx + centerX, qy + centerY);
        const Vec4 gf = evalGroup(qx + centerX, qy + centerY);
        return {gf.x, gf.y, gf.z};
    }
};

struct PyramidSampler {
    PixmapView level0;
    PixmapView atlas;
    float lv[12][4] = {};
    int levels = 1;
    bool normalizeEdges = false;
    bool level0Decal = false;

    PEACH_RASTER_INLINE Vec4 lvl(int k, float u, float v) const {
        if (k <= 0) {
            return level0.sampleLinear(u * lv[0][2], v * lv[0][3], level0Decal);
        }
        if (k >= 12) return {0, 0, 0, 0};
        const float rx = lv[k][0];
        const float ry = lv[k][1];
        const float rw = lv[k][2];
        const float rh = lv[k][3];
        const float cx = u * rw;
        const float cy = v * rh;
        const float sx = clampf(cx, 0.5f, rw - 0.5f) + rx;
        const float sy = clampf(cy, 0.5f, rh - 0.5f) + ry;
        Vec4 col = atlas.sampleLinearClamp(sx, sy);
        if (normalizeEdges) {
            const float covX = clampf(cx + 0.5f, 0.0f, 1.0f) * clampf(rw + 0.5f - cx, 0.0f, 1.0f);
            const float covY = clampf(cy + 0.5f, 0.0f, 1.0f) * clampf(rh + 0.5f - cy, 0.0f, 1.0f);
            const float cov = covX * covY;
            col = scale4(col, cov);
        }
        return col;
    }

    PEACH_RASTER_INLINE Vec4 mip(float u, float v, float lod) const {
        const float maxLod = static_cast<float>(levels - 1);
        lod = clampf(lod, 0.0f, maxLod);
        const int l0 = static_cast<int>(std::floor(lod));
        const float f = lod - static_cast<float>(l0);
        const Vec4 a = lvl(l0, u, v);
        if (f <= 0.0f) return a;
        const int l1 = l0 + 1 < levels ? l0 + 1 : levels - 1;
        return mix4(a, lvl(l1, u, v), f);
    }

    PEACH_RASTER_INLINE Vec4 mipPrecomputed(float u, float v, int l0, int l1, float f) const {
        const Vec4 a = lvl(l0, u, v);
        if (f <= 0.0f) return a;
        return mix4(a, lvl(l1, u, v), f);
    }

    static inline float lodOf(float r) {
        const float arg = r < 2.0f ? r * 0.5f + 1.0f : r;
        if (arg <= 1.0f) return 0.0f;
        return std::max(0.0f, std::log2(arg));
    }
};

static inline float evalG(float x) {
    const float u = x * 0.70710678f * 0.25f + 0.5f;
    if (u <= 0.0f) return 1.0f;
    if (u >= 1.0f) return 0.0f;
    const float t = u * 4.0f - 2.0f;
    const float t2 = t * t;
    const float p =
            ((0.0029544830322265625f * t2 - 0.034454345703125f) * t2 + 0.168212890625f) * t2 -
            0.560546875f;
    return p * t + 0.5f;
}

static inline float evalDisp(float amt, float invH, float d) {
    const float s = clampf(-d * invH, 0.0f, 1.0f);
    const float sq = std::sqrt(std::max((2.0f - s) * s, 0.0f));
    return amt - clampf(sq, 0.0f, 1.0f) * amt;
}

static inline float evalTintBezier(float x) {
    float t = x;
    for (int i = 0; i < 8; ++i) {
        const float mt = 1.0f - t;
        const float xt = 3.0f * mt * mt * t * 0.60938f + 3.0f * mt * t * t * 0.47124f + t * t * t;
        const float dx = 3.0f * mt * mt * 0.60938f +
                         6.0f * mt * t * (0.47124f - 0.60938f) +
                         3.0f * t * t * (1.0f - 0.47124f);
        t = clampf(t - (xt - x) / std::max(dx, 1e-4f), 0.0f, 1.0f);
    }
    const float mt = 1.0f - t;
    return 3.0f * mt * mt * t * 0.00663f + 3.0f * mt * t * t * 0.99115f + t * t * t;
}

static inline float evalHlBand(float e, float fw, float h, float sc, float dd, float curv,
                               bool lin) {
    const float s = h != 0.0f ? clampf(e / h, 0.0f, 1.0f) : (e > 0.0f ? 1.0f : 0.0f);
    const float step = s < 1.0f ? 1.0f : 0.0f;
    const float prof = lin ? (1.0f - s) : (step + ((1.0f - s) - step) * curv);
    const float aa = clampf(e / fw + 0.5f, 0.0f, 1.0f) * clampf((h - e) / fw + 0.5f, 0.0f, 1.0f);
    return prof * aa * clampf((dd - sc) / std::max(1.0f - sc, 1e-6f), 0.0f, 1.0f);
}

static inline float evalHlSch(float x, float b) {
    return x / std::max(1.0f + b - b * x, 1e-6f);
}

struct VibrantParams {
    float m[9] = {};
    float bias[3] = {};
    float alphaRow[4] = {};
    float alphaBias = 0;
    float clampRgb = 0;

    void load(const double* src) {
        for (int i = 0; i < 9; ++i) m[i] = static_cast<float>(src[i]);
        for (int i = 0; i < 3; ++i) bias[i] = static_cast<float>(src[9 + i]);
        for (int i = 0; i < 4; ++i) alphaRow[i] = static_cast<float>(src[12 + i]);
        alphaBias = static_cast<float>(src[16]);
        clampRgb = static_cast<float>(src[17]);
    }

    PEACH_RASTER_INLINE Vec4 eval(Vec4 dd, float k) const {
        Vec3 u = dd.w > 0.0f ? Vec3{dd.x / dd.w, dd.y / dd.w, dd.z / dd.w} : Vec3{0, 0, 0};
        Vec3 v = mat3Mul(m, u);
        v.x += bias[0];
        v.y += bias[1];
        v.z += bias[2];
        if (clampRgb > 0.0f) {
            v.x = mixf(v.x, clampf(v.x, 0.0f, 1.0f), clampRgb);
            v.y = mixf(v.y, clampf(v.y, 0.0f, 1.0f), clampRgb);
            v.z = mixf(v.z, clampf(v.z, 0.0f, 1.0f), clampRgb);
        }
        const float va = clampf(alphaRow[0] * u.x + alphaRow[1] * u.y + alphaRow[2] * u.z +
                                        alphaRow[3] * dd.w + alphaBias,
                                0.0f, 1.0f);
        const float vak = va * k;
        return {v.x * vak, v.y * vak, v.z * vak, vak};
    }
};

// --- Fast path #1: kCapture and kDownsample for capturePyramid / LevelBackdrops::pyramid ---

inline void captureRect(const PixmapView& src, float originX, float originY, float f, float o,
                        bool decal, const SkIRect& area, uint32_t* dst, int dstStride) {
    if (o == 0.0f) {
        for (int iy = area.top(); iy < area.bottom(); ++iy) {
            uint32_t* outRow = dst + iy * dstStride;
            const float cy = originY + (static_cast<float>(iy) + 0.5f) * f;
            for (int ix = area.left(); ix < area.right(); ++ix) {
                const float cx = originX + (static_cast<float>(ix) + 0.5f) * f;
                const Vec4 c = src.sampleLinear(cx, cy, decal);
                outRow[ix] = packRGBA(c.x, c.y, c.z, c.w);
            }
        }
        return;
    }
    for (int iy = area.top(); iy < area.bottom(); ++iy) {
        uint32_t* outRow = dst + iy * dstStride;
        const float cy = originY + (static_cast<float>(iy) + 0.5f) * f;
        const float cy0 = cy - o;
        const float cy1 = cy + o;
        for (int ix = area.left(); ix < area.right(); ++ix) {
            const float cx = originX + (static_cast<float>(ix) + 0.5f) * f;
            const float cx0 = cx - o;
            const float cx1 = cx + o;
            const Vec4 c0 = src.sampleLinear(cx0, cy0, decal);
            const Vec4 c1 = src.sampleLinear(cx1, cy0, decal);
            const Vec4 c2 = src.sampleLinear(cx0, cy1, decal);
            const Vec4 c3 = src.sampleLinear(cx1, cy1, decal);
            outRow[ix] = packRGBA(0.25f * (c0.x + c1.x + c2.x + c3.x),
                                  0.25f * (c0.y + c1.y + c2.y + c3.y),
                                  0.25f * (c0.z + c1.z + c2.z + c3.z),
                                  0.25f * (c0.w + c1.w + c2.w + c3.w));
        }
    }
}

inline void downsampleRect(const PixmapView& src, int dstW, int dstH, bool decal,
                           const SkIRect& area, uint32_t* dst, int dstStride, int dstOffX) {
    constexpr float kA = 1.9601f;
    constexpr float kB = 3.9207f;
    constexpr float kW0 = 0.1055f / 1.0003f;
    constexpr float kW1 = 0.0902f / 1.0003f;
    constexpr float kW2 = 0.0771f / 1.0003f;
    constexpr float kW3 = 0.0564f / 1.0003f;
    const float sx = static_cast<float>(src.width) / static_cast<float>(dstW);
    const float sy = static_cast<float>(src.height) / static_cast<float>(dstH);
    for (int iy = area.top(); iy < area.bottom(); ++iy) {
        uint32_t* outRow = dst + iy * dstStride + dstOffX;
        const float cy = (static_cast<float>(iy) + 0.5f) * sy;
        for (int ix = area.left(); ix < area.right(); ++ix) {
            const float cx = (static_cast<float>(ix) + 0.5f) * sx;
            const Vec4 s0 = src.sampleLinear(cx, cy, decal);
            const Vec4 s1a = src.sampleLinear(cx + kA, cy, decal);
            const Vec4 s1b = src.sampleLinear(cx - kA, cy, decal);
            const Vec4 s1c = src.sampleLinear(cx, cy + kA, decal);
            const Vec4 s1d = src.sampleLinear(cx, cy - kA, decal);
            const Vec4 s2a = src.sampleLinear(cx + kA, cy + kA, decal);
            const Vec4 s2b = src.sampleLinear(cx - kA, cy + kA, decal);
            const Vec4 s2c = src.sampleLinear(cx + kA, cy - kA, decal);
            const Vec4 s2d = src.sampleLinear(cx - kA, cy - kA, decal);
            const Vec4 s3a = src.sampleLinear(cx + kB, cy, decal);
            const Vec4 s3b = src.sampleLinear(cx - kB, cy, decal);
            const Vec4 s3c = src.sampleLinear(cx, cy + kB, decal);
            const Vec4 s3d = src.sampleLinear(cx, cy - kB, decal);
            const float r = kW0 * s0.x + kW1 * (s1a.x + s1b.x + s1c.x + s1d.x) +
                            kW2 * (s2a.x + s2b.x + s2c.x + s2d.x) +
                            kW3 * (s3a.x + s3b.x + s3c.x + s3d.x);
            const float g = kW0 * s0.y + kW1 * (s1a.y + s1b.y + s1c.y + s1d.y) +
                            kW2 * (s2a.y + s2b.y + s2c.y + s2d.y) +
                            kW3 * (s3a.y + s3b.y + s3c.y + s3d.y);
            const float b = kW0 * s0.z + kW1 * (s1a.z + s1b.z + s1c.z + s1d.z) +
                            kW2 * (s2a.z + s2b.z + s2c.z + s2d.z) +
                            kW3 * (s3a.z + s3b.z + s3c.z + s3d.z);
            const float a = kW0 * s0.w + kW1 * (s1a.w + s1b.w + s1c.w + s1d.w) +
                            kW2 * (s2a.w + s2b.w + s2c.w + s2d.w) +
                            kW3 * (s3a.w + s3b.w + s3c.w + s3d.w);
            outRow[ix] = packRGBA(r, g, b, a);
        }
    }
}

inline sk_sp<SkImage> makeSrgbImage(int w, int h, sk_sp<SkData> data) {
    return SkImages::RasterFromData(
            SkImageInfo::Make(w, h, kRGBA_8888_SkColorType, kPremul_SkAlphaType,
                              SkColorSpace::MakeSRGB()),
            std::move(data), static_cast<size_t>(w) * 4);
}

inline bool capturePyramidRaster(SkSurface* parent, const SkImage* backdrop, const double* capture,
                                 int w0, int h0, int sampledDepth, SkTileMode tileMode,
                                 peach_glass::GlassPyramid& out) {
    if (!parent || !isRgba8PremulSrgb(parent->imageInfo())) return false;
    if (tileMode != SkTileMode::kClamp && tileMode != SkTileMode::kDecal) return false;
    SkPixmap srcPm;
    if (!peekRgba8(backdrop, srcPm)) return false;
    PixmapView srcView;
    if (!srcView.init(srcPm)) return false;

    const bool decal = tileMode == SkTileMode::kDecal;
    auto l0Data = SkData::MakeUninitialized(static_cast<size_t>(w0) * h0 * 4);
    auto* l0Pixels = static_cast<uint32_t*>(l0Data->writable_data());
    captureRect(srcView, static_cast<float>(capture[0]), static_cast<float>(capture[1]),
                static_cast<float>(capture[2]), static_cast<float>(capture[3]), decal,
                SkIRect::MakeWH(w0, h0), l0Pixels, w0);
    sk_sp<SkImage> level0 = makeSrgbImage(w0, h0, std::move(l0Data));
    if (!level0) return false;

    double rects[peach_glass_input::kMaxLevels * 4] = {0, 0, static_cast<double>(w0),
                                                       static_cast<double>(h0)};
    int depth = 1;
    int width = w0;
    int height = h0;
    int atlasW = 0;
    int atlasH = 1;
    while (depth < peach_glass_input::kMaxLevels && (width > 1 || height > 1)) {
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
        rects[depth * 4] = atlasW;
        rects[depth * 4 + 2] = width;
        rects[depth * 4 + 3] = height;
        atlasW += width;
        atlasH = std::max(atlasH, height);
        depth++;
    }
    for (int i = depth; i < peach_glass_input::kMaxLevels; i++) {
        rects[i * 4 + 2] = 1;
        rects[i * 4 + 3] = 1;
    }

    const int generatedDepth = std::min(depth, sampledDepth);
    if (generatedDepth <= 1) {
        out = {level0, level0, std::vector<double>(rects, rects + peach_glass_input::kMaxLevels * 4),
               depth};
        return true;
    }
    int generatedAtlasW = 0;
    for (int i = 1; i < generatedDepth; i++) generatedAtlasW += static_cast<int>(rects[i * 4 + 2]);
    generatedAtlasW = std::max(1, generatedAtlasW);
    auto atlasData = SkData::MakeZeroInitialized(static_cast<size_t>(generatedAtlasW) * atlasH * 4);
    auto* atlasPixels = static_cast<uint32_t*>(atlasData->writable_data());

    PixmapView prevView;
    SkPixmap l0Pm;
    if (!peekRgba8(level0.get(), l0Pm) || !prevView.init(l0Pm)) return false;
    std::vector<uint32_t> tmpPrev;
    for (int i = 1; i < generatedDepth; i++) {
        const int x = static_cast<int>(rects[i * 4]);
        const int w = static_cast<int>(rects[i * 4 + 2]);
        const int h = static_cast<int>(rects[i * 4 + 3]);
        downsampleRect(prevView, w, h, decal, SkIRect::MakeWH(w, h), atlasPixels, generatedAtlasW,
                       x);
        if (i + 1 < generatedDepth) {
            // copy this level into contiguous storage so clamp/decal edges match standalone level
            tmpPrev.resize(static_cast<size_t>(w) * h);
            for (int row = 0; row < h; ++row) {
                std::memcpy(tmpPrev.data() + static_cast<size_t>(row) * w,
                            atlasPixels + static_cast<size_t>(row) * generatedAtlasW + x,
                            static_cast<size_t>(w) * 4);
            }
            prevView.base = tmpPrev.data();
            prevView.width = w;
            prevView.height = h;
            prevView.stride = w;
        }
    }
    sk_sp<SkImage> atlas = makeSrgbImage(generatedAtlasW, atlasH, std::move(atlasData));
    if (!atlas) return false;
    out = {std::move(level0), std::move(atlas),
           std::vector<double>(rects, rects + peach_glass_input::kMaxLevels * 4), depth};
    return true;
}

inline bool buildLevelPyramidRaster(SkSurface* parent, const SkImage* base, double factor,
                                    double tap, int sharedWidth, int sharedHeight, int sharedDepth,
                                    const SkIRect& dirty, const peach_glass::GlassPyramid& oldPyr,
                                    const std::vector<sk_sp<SkImage>>& oldLevels,
                                    peach_glass::GlassPyramid& outPyr,
                                    std::vector<sk_sp<SkImage>>& outLevels) {
    if (!parent || !isRgba8PremulSrgb(parent->imageInfo())) return false;
    SkPixmap basePm;
    PixmapView baseView;
    if (!peekRgba8(base, basePm) || !baseView.init(basePm)) return false;

    const bool whole = !oldPyr.level0 ||
                       dirty.contains(SkIRect::MakeWH(base->width(), base->height()));
    auto copyOld = [](const SkImage* img, int w, int h, uint32_t* dst, int dstStride) -> bool {
        SkPixmap pm;
        if (!peekRgba8(img, pm) || pm.width() != w || pm.height() != h) return false;
        const uint8_t* src = static_cast<const uint8_t*>(pm.addr());
        for (int row = 0; row < h; ++row) {
            std::memcpy(dst + static_cast<size_t>(row) * dstStride,
                        src + static_cast<size_t>(row) * pm.rowBytes(),
                        static_cast<size_t>(w) * 4);
        }
        return true;
    };
    const auto bounded = [](SkIRect area, int w, int h) {
        return area.intersect(SkIRect::MakeWH(w, h)) ? area : SkIRect::MakeEmpty();
    };

    double rects[peach_glass_input::kMaxLevels * 4] = {0, 0, static_cast<double>(sharedWidth),
                                                       static_cast<double>(sharedHeight)};
    int atlasW = 0;
    for (int i = 1; i < peach_glass_input::kMaxLevels; i++) {
        const bool generated = i < sharedDepth;
        rects[i * 4] = generated ? atlasW : 0;
        rects[i * 4 + 1] = 0;
        rects[i * 4 + 2] = generated ? sharedWidth >> i : 1;
        rects[i * 4 + 3] = generated ? sharedHeight >> i : 1;
        if (generated) atlasW += sharedWidth >> i;
    }
    const int atlasH = sharedHeight >> 1;
    if (atlasW <= 0 || atlasH <= 0) return false;

    SkIRect region = SkIRect::MakeLTRB(
            static_cast<int>(std::floor(dirty.left() / factor)) - 1,
            static_cast<int>(std::floor(dirty.top() / factor)) - 1,
            static_cast<int>(std::ceil(dirty.right() / factor)) + 1,
            static_cast<int>(std::ceil(dirty.bottom() / factor)) + 1);
    SkIRect area = whole ? SkIRect::MakeWH(sharedWidth, sharedHeight)
                         : bounded(region, sharedWidth, sharedHeight);

    auto l0Data = SkData::MakeUninitialized(static_cast<size_t>(sharedWidth) * sharedHeight * 4);
    auto* l0Pixels = static_cast<uint32_t*>(l0Data->writable_data());
    if (!whole && !copyOld(oldPyr.level0.get(), sharedWidth, sharedHeight, l0Pixels, sharedWidth))
        return false;
    if (!area.isEmpty()) {
        captureRect(baseView, 0.0f, 0.0f, static_cast<float>(factor), static_cast<float>(tap),
                    false, area, l0Pixels, sharedWidth);
    }
    sk_sp<SkImage> level0 = makeSrgbImage(sharedWidth, sharedHeight, std::move(l0Data));
    if (!level0) return false;

    auto atlasData = whole
                             ? SkData::MakeZeroInitialized(static_cast<size_t>(atlasW) * atlasH * 4)
                             : SkData::MakeUninitialized(static_cast<size_t>(atlasW) * atlasH * 4);
    auto* atlasPixels = static_cast<uint32_t*>(atlasData->writable_data());
    if (!whole && !copyOld(oldPyr.atlas.get(), atlasW, atlasH, atlasPixels, atlasW)) return false;

    std::vector<sk_sp<SkImage>> levels(sharedDepth);
    sk_sp<SkImage> prev = level0;
    for (int i = 1; i < sharedDepth; i++) {
        const int x = static_cast<int>(rects[i * 4]);
        const int w = sharedWidth >> i;
        const int h = sharedHeight >> i;
        region = SkIRect::MakeLTRB(region.left() / 2 - 3, region.top() / 2 - 3,
                                   (region.right() + 1) / 2 + 3, (region.bottom() + 1) / 2 + 3);
        area = whole ? SkIRect::MakeWH(w, h) : bounded(region, w, h);
        if (area.isEmpty()) {
            if (i < static_cast<int>(oldLevels.size()) && oldLevels[i])
                prev = levels[i] = oldLevels[i];
            continue;
        }
        SkPixmap prevPm;
        PixmapView prevView;
        if (!peekRgba8(prev.get(), prevPm) || !prevView.init(prevPm)) return false;
        if (i + 1 == sharedDepth) {
            downsampleRect(prevView, w, h, false, area, atlasPixels, atlasW, x);
        } else {
            auto lvlData = SkData::MakeUninitialized(static_cast<size_t>(w) * h * 4);
            auto* lvlPixels = static_cast<uint32_t*>(lvlData->writable_data());
            if (!whole) {
                const SkImage* oldL =
                        i < static_cast<int>(oldLevels.size()) ? oldLevels[i].get() : nullptr;
                if (!copyOld(oldL, w, h, lvlPixels, w)) return false;
            }
            downsampleRect(prevView, w, h, false, area, lvlPixels, w, 0);
            for (int row = area.top(); row < area.bottom(); ++row) {
                std::memcpy(atlasPixels + static_cast<size_t>(row) * atlasW + x + area.left(),
                            lvlPixels + static_cast<size_t>(row) * w + area.left(),
                            static_cast<size_t>(area.width()) * 4);
            }
            levels[i] = makeSrgbImage(w, h, std::move(lvlData));
            if (!levels[i]) return false;
            prev = levels[i];
        }
    }
    sk_sp<SkImage> atlas = makeSrgbImage(atlasW, atlasH, std::move(atlasData));
    if (!atlas) return false;
    outPyr = {std::move(level0), std::move(atlas),
              std::vector<double>(rects, rects + peach_glass_input::kMaxLevels * 4), sharedDepth};
    outLevels = std::move(levels);
    return true;
}

// --- Fast path #2: kVariableBlurBody ---

inline bool drawVariableBlurRaster(SkCanvas* canvas, SkSurface* parent,
                                   const peach_glass::GlassPyramid& pyramid,
                                   const SkImage* maskImage, const double* uniforms,
                                   const SkRect& localRect, float alpha) {
    if (!canvas || !parent || !maskImage || !isRgba8PremulSrgb(parent->imageInfo())) return false;
    const SkMatrix total = canvas->getTotalMatrix();
    if (!total.isScaleTranslate() || !(total.getScaleX() > 0.0f) || !(total.getScaleY() > 0.0f))
        return false;
    SkIRect devGlobalBounds;
    SkPixmap canvasPm;
    if (canvas->peekPixels(&canvasPm)) {
        devGlobalBounds = SkIRect::MakeWH(canvasPm.width(), canvasPm.height());
    } else {
        const SkDevice* dev = SkCanvasPriv::TopDevice(canvas);
        if (!dev || !dev->deviceToGlobal().asM33().isTranslate()) return false;
        const SkMatrix devToGlobal = dev->deviceToGlobal().asM33();
        const int devOffX = static_cast<int>(std::lround(devToGlobal.getTranslateX()));
        const int devOffY = static_cast<int>(std::lround(devToGlobal.getTranslateY()));
        devGlobalBounds = SkIRect::MakeXYWH(devOffX, devOffY, dev->width(), dev->height());
    }

    SkPixmap l0Pm, atPm, maskPm;
    if (!peekRgba8(pyramid.level0.get(), l0Pm) || !peekRgba8(pyramid.atlas.get(), atPm) ||
        !peekRgba8(maskImage, maskPm) || maskPm.height() < 384)
        return false;

    PyramidSampler sampler;
    if (!sampler.level0.init(l0Pm) || !sampler.atlas.init(atPm)) return false;
    PixmapView maskView;
    if (!maskView.init(maskPm)) return false;

    SkIRect bounds = total.mapRect(localRect).round();
    if (!bounds.intersect(canvas->getDeviceClipBounds()) || !bounds.intersect(devGlobalBounds) ||
        bounds.isEmpty())
        return true;

    for (int i = 0; i < 12; ++i) {
        sampler.lv[i][0] = static_cast<float>(uniforms[i * 4 + 0]);
        sampler.lv[i][1] = static_cast<float>(uniforms[i * 4 + 1]);
        sampler.lv[i][2] = static_cast<float>(uniforms[i * 4 + 2]);
        sampler.lv[i][3] = static_cast<float>(uniforms[i * 4 + 3]);
    }
    sampler.levels = std::max(1, static_cast<int>(uniforms[48]));
    sampler.normalizeEdges = true;
    sampler.level0Decal = true;

    constexpr size_t kBase = 49;
    const float uvA0 = static_cast<float>(uniforms[kBase + 0]);
    const float uvA1 = static_cast<float>(uniforms[kBase + 1]);
    const float uvA2 = static_cast<float>(uniforms[kBase + 2]);
    const float uvA3 = static_cast<float>(uniforms[kBase + 3]);
    const float uvBx = static_cast<float>(uniforms[kBase + 4]);
    const float uvBy = static_cast<float>(uniforms[kBase + 5]);
    const float maskOrigin = static_cast<float>(uniforms[kBase + 6]);
    const float maskHeight = static_cast<float>(uniforms[kBase + 7]);
    const float radius = static_cast<float>(uniforms[kBase + 8]);
    const float fillRadius = static_cast<float>(uniforms[kBase + 9]);
    const float foBaseX = static_cast<float>(uniforms[kBase + 10]);
    const float foBaseY = static_cast<float>(uniforms[kBase + 11]);
    const float foBaseZ = static_cast<float>(uniforms[kBase + 12]);
    const float plateOpacity = static_cast<float>(uniforms[kBase + 13]);
    const float plateR = static_cast<float>(uniforms[kBase + 14]);
    const float plateG = static_cast<float>(uniforms[kBase + 15]);
    const float plateB = static_cast<float>(uniforms[kBase + 16]);
    float cm[20];
    for (int i = 0; i < 20; ++i) cm[i] = static_cast<float>(uniforms[kBase + 17 + i]);

    const float invLv0W = 1.0f / std::max(sampler.lv[0][2], 1e-6f);
    const float invLv0H = 1.0f / std::max(sampler.lv[0][3], 1e-6f);
    const float maxLod = static_cast<float>(sampler.levels - 1);

    const float fillLodRaw = PyramidSampler::lodOf(fillRadius);
    const float fillOx = fillLodRaw * 0.25f * invLv0W;
    const float fillOy = fillLodRaw * 0.25f * invLv0H;
    const float fillLod = clampf(fillLodRaw, 0.0f, maxLod);
    const int fillL0 = static_cast<int>(std::floor(fillLod));
    const int fillL1 = fillL0 + 1 < sampler.levels ? fillL0 + 1 : sampler.levels - 1;
    const float fillF = fillLod - static_cast<float>(fillL0);

    const float invSx = 1.0f / total.getScaleX();
    const float invSy = 1.0f / total.getScaleY();
    const float tx = total.getTranslateX();
    const float ty = total.getTranslateY();
    const float duvx = uvA0 * invSx;
    const float duvy = uvA1 * invSx;

    const int bw = bounds.width();
    const int bh = bounds.height();
    auto data = SkData::MakeUninitialized(static_cast<size_t>(bw) * bh * 4);
    auto* pixels = static_cast<uint32_t*>(data->writable_data());

    const float px0 = (static_cast<float>(bounds.left()) + 0.5f - tx) * invSx;
    const float invMaskH = 384.0f / maskHeight;
    const bool axisAligned = (uvA1 == 0.0f && uvA2 == 0.0f);

    // hoisted vertical state for a single (level, v) scanline tap when uv is axis-aligned
    struct RowTap {
        const uint32_t* row0 = nullptr;
        const uint32_t* row1 = nullptr;
        float wy0 = 0.0f, wy1 = 0.0f;
        float rx = 0.0f, rw = 0.0f;
        int imgW = 0;
        bool isLevel0 = false;

        void init(const PyramidSampler& s, int k, float vCoord) {
            constexpr float kInv = 1.0f / 255.0f;
            if (k <= 0) {
                isLevel0 = true;
                rw = s.lv[0][2];
                imgW = s.level0.width;
                const float fy = vCoord * s.lv[0][3] - 0.5f;
                const int y0 = static_cast<int>(std::floor(fy));
                const float ty = fy - static_cast<float>(y0);
                row0 = (y0 >= 0 && y0 < s.level0.height) ? s.level0.base + y0 * s.level0.stride
                                                         : nullptr;
                row1 = (y0 + 1 >= 0 && y0 + 1 < s.level0.height)
                               ? s.level0.base + (y0 + 1) * s.level0.stride
                               : nullptr;
                wy0 = (1.0f - ty) * kInv;
                wy1 = ty * kInv;
            } else {
                isLevel0 = false;
                rx = s.lv[k][0];
                const float ry = s.lv[k][1];
                rw = s.lv[k][2];
                const float rh = s.lv[k][3];
                imgW = s.atlas.width;
                const float cy = vCoord * rh;
                const float covY =
                        clampf(cy + 0.5f, 0.0f, 1.0f) * clampf(rh + 0.5f - cy, 0.0f, 1.0f);
                const float sy = clampf(cy, 0.5f, rh - 0.5f) + ry;
                const float fy = clampf(sy - 0.5f, 0.0f, static_cast<float>(s.atlas.height - 1));
                const int iy0 = static_cast<int>(fy);
                const int iy1 = iy0 + 1 < s.atlas.height ? iy0 + 1 : iy0;
                const float ty = fy - static_cast<float>(iy0);
                row0 = s.atlas.base + iy0 * s.atlas.stride;
                row1 = s.atlas.base + iy1 * s.atlas.stride;
                wy0 = (1.0f - ty) * covY * kInv;
                wy1 = ty * covY * kInv;
            }
        }

        PEACH_RASTER_INLINE Vec4 sample(float uCoord) const {
            if (isLevel0) {
                const float fx = uCoord * rw - 0.5f;
                const int x0 = static_cast<int>(std::floor(fx));
                const float tx = fx - static_cast<float>(x0);
                if (row0 && row1 && x0 >= 0 && x0 + 1 < imgW) {
                    const uint32_t p00 = row0[x0], p10 = row0[x0 + 1];
                    const uint32_t p01 = row1[x0], p11 = row1[x0 + 1];
                    const float w00 = (1.0f - tx) * wy0, w10 = tx * wy0;
                    const float w01 = (1.0f - tx) * wy1, w11 = tx * wy1;
                    return {static_cast<float>(p00 & 0xFFu) * w00 +
                                    static_cast<float>(p10 & 0xFFu) * w10 +
                                    static_cast<float>(p01 & 0xFFu) * w01 +
                                    static_cast<float>(p11 & 0xFFu) * w11,
                            static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                                    static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                                    static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                                    static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                            static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                                    static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                                    static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                                    static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                            static_cast<float>(p00 >> 24) * w00 +
                                    static_cast<float>(p10 >> 24) * w10 +
                                    static_cast<float>(p01 >> 24) * w01 +
                                    static_cast<float>(p11 >> 24) * w11};
                }
                if ((!row0 && !row1) || x0 + 1 < 0 || x0 >= imgW) return {0, 0, 0, 0};
                const bool in0 = x0 >= 0 && x0 < imgW;
                const bool in1 = x0 + 1 >= 0 && x0 + 1 < imgW;
                const uint32_t p00 = (row0 && in0) ? row0[x0] : 0u;
                const uint32_t p10 = (row0 && in1) ? row0[x0 + 1] : 0u;
                const uint32_t p01 = (row1 && in0) ? row1[x0] : 0u;
                const uint32_t p11 = (row1 && in1) ? row1[x0 + 1] : 0u;
                const float w00 = (1.0f - tx) * wy0, w10 = tx * wy0;
                const float w01 = (1.0f - tx) * wy1, w11 = tx * wy1;
                return {static_cast<float>(p00 & 0xFFu) * w00 +
                                static_cast<float>(p10 & 0xFFu) * w10 +
                                static_cast<float>(p01 & 0xFFu) * w01 +
                                static_cast<float>(p11 & 0xFFu) * w11,
                        static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                                static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                                static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                                static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                        static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                                static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                                static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                                static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                        static_cast<float>(p00 >> 24) * w00 +
                                static_cast<float>(p10 >> 24) * w10 +
                                static_cast<float>(p01 >> 24) * w01 +
                                static_cast<float>(p11 >> 24) * w11};
            }
            const float cx = uCoord * rw;
            const float covX =
                    (cx >= 0.5f && cx <= rw - 0.5f)
                            ? 1.0f
                            : (clampf(cx + 0.5f, 0.0f, 1.0f) * clampf(rw + 0.5f - cx, 0.0f, 1.0f));
            const float sx = clampf(cx, 0.5f, rw - 0.5f) + rx;
            const float fx = clampf(sx - 0.5f, 0.0f, static_cast<float>(imgW - 1));
            const int ix0 = static_cast<int>(fx);
            const int ix1 = ix0 + 1 < imgW ? ix0 + 1 : ix0;
            const float tx = fx - static_cast<float>(ix0);
            const uint32_t p00 = row0[ix0], p10 = row0[ix1];
            const uint32_t p01 = row1[ix0], p11 = row1[ix1];
            const float w00 = (1.0f - tx) * covX * wy0;
            const float w10 = tx * covX * wy0;
            const float w01 = (1.0f - tx) * covX * wy1;
            const float w11 = tx * covX * wy1;
            return {static_cast<float>(p00 & 0xFFu) * w00 + static_cast<float>(p10 & 0xFFu) * w10 +
                            static_cast<float>(p01 & 0xFFu) * w01 +
                            static_cast<float>(p11 & 0xFFu) * w11,
                    static_cast<float>((p00 >> 8) & 0xFFu) * w00 +
                            static_cast<float>((p10 >> 8) & 0xFFu) * w10 +
                            static_cast<float>((p01 >> 8) & 0xFFu) * w01 +
                            static_cast<float>((p11 >> 8) & 0xFFu) * w11,
                    static_cast<float>((p00 >> 16) & 0xFFu) * w00 +
                            static_cast<float>((p10 >> 16) & 0xFFu) * w10 +
                            static_cast<float>((p01 >> 16) & 0xFFu) * w01 +
                            static_cast<float>((p11 >> 16) & 0xFFu) * w11,
                    static_cast<float>(p00 >> 24) * w00 + static_cast<float>(p10 >> 24) * w10 +
                            static_cast<float>(p01 >> 24) * w01 +
                            static_cast<float>(p11 >> 24) * w11};
        }
    };

    for (int iy = bounds.top(); iy < bounds.bottom(); ++iy) {
        const float py = (static_cast<float>(iy) + 0.5f - ty) * invSy;
        const float j = clampf((py - maskOrigin) * invMaskH - 0.5f, 0.0f, 383.0f);
        const Vec4 mSample = maskView.sampleLinearClamp(0.5f, j + 0.5f);
        const float r = radius * mSample.x;
        const float baseLodRaw = PyramidSampler::lodOf(r);
        const float baseOx = baseLodRaw * 0.25f * invLv0W;
        const float baseOy = baseLodRaw * 0.25f * invLv0H;
        const float baseLod = clampf(baseLodRaw, 0.0f, maxLod);
        const int baseL0 = static_cast<int>(std::floor(baseLod));
        const int baseL1 = baseL0 + 1 < sampler.levels ? baseL0 + 1 : sampler.levels - 1;
        const float baseF = baseLod - static_cast<float>(baseL0);
        const bool singleBaseTap = (baseOx == 0.0f && baseOy == 0.0f);

        const float fox = foBaseX * mSample.y;
        const float foy = foBaseY * mSample.y;
        const float foz = foBaseZ * mSample.y;
        const bool needBase = foz < 1.0f;
        const bool needFill = (fox != 0.0f || foy != 0.0f || foz != 0.0f);
        const float foBaseKeep = 1.0f - fox - foy;

        float u = uvA0 * px0 + uvA2 * py + uvBx;
        float v = uvA1 * px0 + uvA3 * py + uvBy;
        uint32_t* outRow = pixels + static_cast<size_t>(iy - bounds.top()) * bw;

        if (axisAligned) {
            RowTap bp0, bm0, bp1, bm1, fp0, fm0, fp1, fm1;
            const bool baseLerp = baseF > 0.0f;
            const bool fillLerp = fillF > 0.0f;
            if (needBase) {
                if (singleBaseTap) {
                    bp0.init(sampler, baseL0, v);
                    if (baseLerp) bp1.init(sampler, baseL1, v);
                } else {
                    bp0.init(sampler, baseL0, v + baseOy);
                    bm0.init(sampler, baseL0, v - baseOy);
                    if (baseLerp) {
                        bp1.init(sampler, baseL1, v + baseOy);
                        bm1.init(sampler, baseL1, v - baseOy);
                    }
                }
            }
            if (needFill) {
                fp0.init(sampler, fillL0, v + fillOy);
                fm0.init(sampler, fillL0, v - fillOy);
                if (fillLerp) {
                    fp1.init(sampler, fillL1, v + fillOy);
                    fm1.init(sampler, fillL1, v - fillOy);
                }
            }
            for (int i = 0; i < bw; ++i, u += duvx) {
                Vec3 c = {0, 0, 0};
                if (needBase) {
                    Vec4 base;
                    if (singleBaseTap) {
                        const Vec4 a = bp0.sample(u);
                        base = baseLerp ? mix4(a, bp1.sample(u), baseF) : a;
                    } else {
                        const float up = u + baseOx, um = u - baseOx;
                        Vec4 s0 = add4(add4(bp0.sample(up), bp0.sample(um)),
                                       add4(bm0.sample(up), bm0.sample(um)));
                        if (baseLerp) {
                            Vec4 s1 = add4(add4(bp1.sample(up), bp1.sample(um)),
                                           add4(bm1.sample(up), bm1.sample(um)));
                            s0 = mix4(s0, s1, baseF);
                        }
                        base = scale4(s0, 0.25f);
                    }
                    c = straight(base);
                }
                if (needFill) {
                    const float up = u + fillOx, um = u - fillOx;
                    Vec4 s0 = add4(fp0.sample(up), fm0.sample(um));
                    if (fillLerp) {
                        Vec4 s1 = add4(fp1.sample(up), fm1.sample(um));
                        s0 = mix4(s0, s1, fillF);
                    }
                    const Vec3 f = straight(scale4(s0, 0.5f));
                    if (!needBase) {
                        c = f;
                    } else {
                        const Vec3 mixed = {
                                fox * std::min(c.x, f.x) + foy * std::max(c.x, f.x) +
                                        foBaseKeep * c.x,
                                fox * std::min(c.y, f.y) + foy * std::max(c.y, f.y) +
                                        foBaseKeep * c.y,
                                fox * std::min(c.z, f.z) + foy * std::max(c.z, f.z) +
                                        foBaseKeep * c.z,
                        };
                        c = mix3(mixed, f, foz);
                    }
                }
                if (plateOpacity != 0.0f) {
                    c.x = mixf(c.x, plateR, plateOpacity);
                    c.y = mixf(c.y, plateG, plateOpacity);
                    c.z = mixf(c.z, plateB, plateOpacity);
                }
                const float or_ = cm[0] * c.x + cm[1] * c.y + cm[2] * c.z + cm[3] + cm[4];
                const float og = cm[5] * c.x + cm[6] * c.y + cm[7] * c.z + cm[8] + cm[9];
                const float ob = cm[10] * c.x + cm[11] * c.y + cm[12] * c.z + cm[13] + cm[14];
                const float oa = cm[15] * c.x + cm[16] * c.y + cm[17] * c.z + cm[18] + cm[19];
                outRow[i] = packRGBA(or_, og, ob, oa);
            }
            continue;
        }

        for (int i = 0; i < bw; ++i, u += duvx, v += duvy) {
            Vec3 c = {0, 0, 0};
            if (needBase) {
                Vec4 base;
                if (singleBaseTap) {
                    base = sampler.mipPrecomputed(u, v, baseL0, baseL1, baseF);
                } else {
                    const Vec4 b0 = sampler.mipPrecomputed(u + baseOx, v + baseOy, baseL0, baseL1, baseF);
                    const Vec4 b1 = sampler.mipPrecomputed(u - baseOx, v - baseOy, baseL0, baseL1, baseF);
                    const Vec4 b2 = sampler.mipPrecomputed(u + baseOx, v - baseOy, baseL0, baseL1, baseF);
                    const Vec4 b3 = sampler.mipPrecomputed(u - baseOx, v + baseOy, baseL0, baseL1, baseF);
                    base = {0.25f * (b0.x + b1.x + b2.x + b3.x), 0.25f * (b0.y + b1.y + b2.y + b3.y),
                            0.25f * (b0.z + b1.z + b2.z + b3.z), 0.25f * (b0.w + b1.w + b2.w + b3.w)};
                }
                c = straight(base);
            }
            if (needFill) {
                const Vec4 f0 = sampler.mipPrecomputed(u + fillOx, v + fillOy, fillL0, fillL1, fillF);
                const Vec4 f1 = sampler.mipPrecomputed(u - fillOx, v - fillOy, fillL0, fillL1, fillF);
                const Vec4 filled = {0.5f * (f0.x + f1.x), 0.5f * (f0.y + f1.y),
                                     0.5f * (f0.z + f1.z), 0.5f * (f0.w + f1.w)};
                const Vec3 f = straight(filled);
                if (!needBase) {
                    c = f;
                } else {
                    const Vec3 mixed = {
                            fox * std::min(c.x, f.x) + foy * std::max(c.x, f.x) + foBaseKeep * c.x,
                            fox * std::min(c.y, f.y) + foy * std::max(c.y, f.y) + foBaseKeep * c.y,
                            fox * std::min(c.z, f.z) + foy * std::max(c.z, f.z) + foBaseKeep * c.z,
                    };
                    c = mix3(mixed, f, foz);
                }
            }
            if (plateOpacity != 0.0f) {
                c.x = mixf(c.x, plateR, plateOpacity);
                c.y = mixf(c.y, plateG, plateOpacity);
                c.z = mixf(c.z, plateB, plateOpacity);
            }
            const float or_ = cm[0] * c.x + cm[1] * c.y + cm[2] * c.z + cm[3] + cm[4];
            const float og = cm[5] * c.x + cm[6] * c.y + cm[7] * c.z + cm[8] + cm[9];
            const float ob = cm[10] * c.x + cm[11] * c.y + cm[12] * c.z + cm[13] + cm[14];
            const float oa = cm[15] * c.x + cm[16] * c.y + cm[17] * c.z + cm[18] + cm[19];
            outRow[i] = packRGBA(or_, og, ob, oa);
        }
    }

    auto img = SkImages::RasterFromData(
            SkImageInfo::Make(bw, bh, kRGBA_8888_SkColorType, kPremul_SkAlphaType,
                              parent->imageInfo().refColorSpace()),
            std::move(data), static_cast<size_t>(bw) * 4);
    if (!img) return false;
    SkPaint paint;
    if (alpha < 1.0f) paint.setAlphaf(alpha);
    canvas->save();
    canvas->resetMatrix();
    canvas->drawImage(img, static_cast<float>(bounds.left()), static_cast<float>(bounds.top()),
                      SkSamplingOptions(), &paint);
    canvas->restore();
    return true;
}

// --- Fast path #3: GlassMaterial::draw (fused & unfused material + tint + highlight + glow) ---

struct MaterialLayout {
    int uvA = -1, uvB = -1, center = -1, halfSize = -1, radius = -1, px = -1;
    int cornerRadii = -1;
    int groupCount = -1, groupSpacing = -1, groupOwner = -1, groupRect = -1, groupInfo = -1;
    int refr = -1, refrT = -1, refrOpacity = -1;
    int blurAlpha = -1, blurDist = -1, blurRadius = -1;
    int fill = -1, fillOn = -1;
    int bleed = -1, bleedMix = -1, bleedDark = -1;
    int faceM = -1, faceB = -1, faceOpacity = -1, maxLumaC = -1;
    int bleedM = -1, bleedB = -1;
    int shadow = -1, shadowCol = -1;
    int ring = -1, ringMask = -1;
    int kfh = -1, kfh2 = -1, kfhFlags = -1;
};

struct GlassDrawArgs {
    const MaterialLayout& layout;
    const SkShader* bodyField;
    const double* matBuf;
    size_t matBufSize;
    size_t baseSize;
    const SkImage* level0;
    const SkImage* atlas;
    const SkImage* backdrop;
    SkRect materialRect;
    SkRect layerRect;
    bool grouped;
    bool hasCorners;
    bool fuse;
    bool hasTint;
    double tintFillOffset;
    const double* tintVibrant;
    bool hasHl;
    const double* hlParams;  // 15 doubles: dir(2), heights(4), spreads(4), amounts(4), curvature(1)
    const double* hlVibrant;
    bool hasGlow;
    double glowOpacity;
    const double* glowVibrant;
};

inline bool drawGlassMaterialRaster(SkCanvas* canvas, SkSurface* parent, const GlassDrawArgs& args) {
    if (!canvas || !parent || !isRgba8PremulSrgb(parent->imageInfo())) return false;
    const SkMatrix total = canvas->getTotalMatrix();
    if (!total.isScaleTranslate() || !(total.getScaleX() > 0.0f) || !(total.getScaleY() > 0.0f))
        return false;
    SkDevice* dev = SkCanvasPriv::TopDevice(canvas);
    int devOffX = 0, devOffY = 0;
    SkIRect devGlobalBounds;
    bool useCanvasPeek = false;
    {
        SkPixmap basePm;
        if (canvas->peekPixels(&basePm)) {
            useCanvasPeek = true;
            devGlobalBounds = SkIRect::MakeWH(basePm.width(), basePm.height());
        } else {
            if (!dev || !dev->deviceToGlobal().asM33().isTranslate()) return false;
            const SkMatrix devToGlobal = dev->deviceToGlobal().asM33();
            devOffX = static_cast<int>(std::lround(devToGlobal.getTranslateX()));
            devOffY = static_cast<int>(std::lround(devToGlobal.getTranslateY()));
            devGlobalBounds = SkIRect::MakeXYWH(devOffX, devOffY, dev->width(), dev->height());
        }
    }
    auto peekDst = [&](SkPixmap& pm) -> bool {
        return useCanvasPeek ? canvas->peekPixels(&pm) : (dev && dev->peekPixels(&pm));
    };

    SkPixmap l0Pm, atPm, bgPm;
    if (!peekRgba8(args.level0, l0Pm) || !peekRgba8(args.atlas, atPm)) return false;
    PixmapView bgView;
    const bool runTint = !args.fuse && args.hasTint;
    const bool runHl = !args.fuse && args.hasHl;
    const bool runGlow = args.hasGlow;
    if (runTint || runHl || runGlow) {
        // verify target supports raster peek BEFORE mutating the canvas so we never partial-draw on fallback
        SkPixmap checkPm;
        PixmapView checkView;
        if (!peekDst(checkPm) || !checkView.init(checkPm)) return false;
    }

    if (args.fuse) {
        if (!peekRgba8(args.backdrop, bgPm) || !bgView.init(bgPm)) return false;
    }

    PyramidSampler sampler;
    if (!sampler.level0.init(l0Pm) || !sampler.atlas.init(atPm)) return false;
    sampler.normalizeEdges = false;
    sampler.level0Decal = false;
    for (int i = 0; i < 12; ++i) {
        sampler.lv[i][0] = static_cast<float>(args.matBuf[i * 4 + 0]);
        sampler.lv[i][1] = static_cast<float>(args.matBuf[i * 4 + 1]);
        sampler.lv[i][2] = static_cast<float>(args.matBuf[i * 4 + 2]);
        sampler.lv[i][3] = static_cast<float>(args.matBuf[i * 4 + 3]);
    }
    sampler.levels = std::max(1, static_cast<int>(args.matBuf[48]));

    const MaterialLayout& lo = args.layout;
    auto flt = [&](int idx, int comp = 0) -> float {
        return static_cast<float>(args.matBuf[idx + comp]);
    };

    const float uvA0 = flt(lo.uvA, 0), uvA1 = flt(lo.uvA, 1), uvA2 = flt(lo.uvA, 2),
                uvA3 = flt(lo.uvA, 3);
    const float uvBx = flt(lo.uvB, 0), uvBy = flt(lo.uvB, 1);
    const float centerX = flt(lo.center, 0), centerY = flt(lo.center, 1);
    const float halfX = flt(lo.halfSize, 0), halfY = flt(lo.halfSize, 1);
    const float radius = flt(lo.radius, 0);
    const float pxUniform = flt(lo.px, 0);

    ShapeEvaluator shape;
    if (args.grouped) {
        if (lo.groupCount < 0 || lo.groupRect < 0 || lo.groupInfo < 0) return false;
        if (args.bodyField && !shape.setField(*args.bodyField)) return false;
        float gRect[36], gInfo[18];
        for (int i = 0; i < 36; ++i) gRect[i] = flt(lo.groupRect, i);
        for (int i = 0; i < 18; ++i) gInfo[i] = flt(lo.groupInfo, i);
        shape.initGroup(centerX, centerY, static_cast<int>(flt(lo.groupCount)),
                        flt(lo.groupSpacing), static_cast<int>(flt(lo.groupOwner)), gRect, gInfo);
    } else if (args.hasCorners) {
        if (lo.cornerRadii < 0) return false;
        float cr[4] = {flt(lo.cornerRadii, 0), flt(lo.cornerRadii, 1), flt(lo.cornerRadii, 2),
                       flt(lo.cornerRadii, 3)};
        shape.initCorners(centerX, centerY, halfX, halfY, cr);
    } else {
        shape.initSingle(centerX, centerY, halfX, halfY, radius);
    }

    const float refr0 = flt(lo.refr, 0), refr1 = flt(lo.refr, 1), refr2 = flt(lo.refr, 2),
                refr3 = flt(lo.refr, 3);
    const float refrT0 = flt(lo.refrT, 0), refrT1 = flt(lo.refrT, 1);
    const float refrOpacity = flt(lo.refrOpacity);
    const float invRefrTDen =
            (refrT1 != refrT0) ? 1.0f / (refrT1 - refrT0) : 0.0f;
    float blurAlpha[4], blurDist[4], invBlurDen[3];
    for (int i = 0; i < 4; ++i) {
        blurAlpha[i] = flt(lo.blurAlpha, i);
        blurDist[i] = flt(lo.blurDist, i);
    }
    for (int i = 0; i < 3; ++i) {
        const float den = blurDist[i + 1] - blurDist[i];
        invBlurDen[i] = den != 0.0f ? 1.0f / den : 0.0f;
    }
    const float blurRadius = flt(lo.blurRadius);

    const float fill0 = flt(lo.fill, 0), fill1 = flt(lo.fill, 1), fill2 = flt(lo.fill, 2),
                fill3 = flt(lo.fill, 3);
    const bool fillOn = flt(lo.fillOn) > 0.0f;
    const float fillKeep = 1.0f - fill1 - fill2;
    const float maxLod = static_cast<float>(sampler.levels - 1);
    const float fillLodRaw = fillOn ? PyramidSampler::lodOf(fill0) : 0.0f;
    const float fillOx = fillLodRaw * 0.25f / std::max(sampler.lv[0][2], 1e-6f);
    const float fillOy = fillLodRaw * 0.25f / std::max(sampler.lv[0][3], 1e-6f);
    const float fillLod = clampf(fillLodRaw, 0.0f, maxLod);
    const int fillL0 = static_cast<int>(std::floor(fillLod));
    const int fillL1 = fillL0 + 1 < sampler.levels ? fillL0 + 1 : sampler.levels - 1;
    const float fillF = fillLod - static_cast<float>(fillL0);

    const float bleed0 = flt(lo.bleed, 0), bleed1 = flt(lo.bleed, 1), bleed2 = flt(lo.bleed, 2);
    const float bleedMix0 = flt(lo.bleedMix, 0), bleedMix1 = flt(lo.bleedMix, 1),
                bleedMix2 = flt(lo.bleedMix, 2);
    const bool bleedOn = bleedMix2 != 0.0f;
    const float bleedDen = bleedMix1 - bleedMix0;
    const float invBleedDen = bleedDen != 0.0f ? 1.0f / bleedDen : 0.0f;
    const float bleedDark0 = flt(lo.bleedDark, 0), bleedDark1 = flt(lo.bleedDark, 1);
    const float bleedLod = bleedOn ? clampf(PyramidSampler::lodOf(bleed2), 0.0f, maxLod) : 0.0f;
    const int bleedL0 = static_cast<int>(std::floor(bleedLod));
    const int bleedL1 = bleedL0 + 1 < sampler.levels ? bleedL0 + 1 : sampler.levels - 1;
    const float bleedFrac = bleedLod - static_cast<float>(bleedL0);

    float faceM[9], faceB[3], bleedM[9], bleedB[3];
    for (int i = 0; i < 9; ++i) {
        faceM[i] = flt(lo.faceM, i);
        bleedM[i] = flt(lo.bleedM, i);
    }
    for (int i = 0; i < 3; ++i) {
        faceB[i] = flt(lo.faceB, i);
        bleedB[i] = flt(lo.bleedB, i);
    }
    const float faceOpacity = flt(lo.faceOpacity);
    const float maxLumaC = flt(lo.maxLumaC);
    const float shX = flt(lo.shadow, 0), shY = flt(lo.shadow, 1), shZ = flt(lo.shadow, 2),
                shW = flt(lo.shadow, 3);
    const float shZSqrt2 = shZ * 1.41421356f;
    const Vec4 shadowCol = {flt(lo.shadowCol, 0), flt(lo.shadowCol, 1), flt(lo.shadowCol, 2),
                            flt(lo.shadowCol, 3)};
    const float ring0 = flt(lo.ring, 0), ring1 = flt(lo.ring, 1), ring2 = flt(lo.ring, 2),
                ring3 = flt(lo.ring, 3);
    const float invRing2 = 1.0f / std::max(ring2, 1e-6f);
    const float ringMask = flt(lo.ringMask);
    const float kfhX = flt(lo.kfh, 0), kfhY = flt(lo.kfh, 1), kfhZ = flt(lo.kfh, 2),
                kfhW = flt(lo.kfh, 3);
    const float invKfhSp = 1.0f / std::max(1.0f - kfhW, 1e-6f);
    const float kfh2X = flt(lo.kfh2, 0), kfh2Y = flt(lo.kfh2, 1), kfh2Z = flt(lo.kfh2, 2),
                kfh2W = flt(lo.kfh2, 3);
    const bool kfhFlag0 = flt(lo.kfhFlags, 0) > 0.5f;
    const bool kfhFlag1 = flt(lo.kfhFlags, 1) > 0.5f;

    auto blurAt = [&](float dd) -> float {
        float acc = 0.0f;
        for (int i = 0; i < 3; ++i) {
            if (invBlurDen[i] != 0.0f) {
                acc += blurAlpha[i + 1] * clampf((dd - blurDist[i]) * invBlurDen[i], 0.0f, 1.0f);
            }
        }
        return (blurAlpha[0] - acc) * blurRadius;
    };

    auto faceMatrix = [&](Vec3 c) -> Vec3 {
        if (maxLumaC > 0.0f) {
            const float l = c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f;
            const float q = clampf(1.0f - l * maxLumaC, 0.0f, 1.0f);
            const float sat = 1.0f + 0.3f * (1.0f - q);
            const float ql = q * l;
            c.x = ql + (q * c.x - ql) * sat;
            c.y = ql + (q * c.y - ql) * sat;
            c.z = ql + (q * c.z - ql) * sat;
        }
        const Vec3 r = mat3Mul(faceM, c);
        return {r.x + faceB[0], r.y + faceB[1], r.z + faceB[2]};
    };

    auto evalMaterialPixel = [&](float px, float py, float d, float nx, float ny, float fw,
                                 float u, float v, float& outCov) -> Vec4 {
        const float invFw = 1.0f / std::max(fw, 1e-4f);
        const float cov = clampf(0.5f - d * invFw, 0.0f, 1.0f);
        outCov = cov;
        const float gx = uvA0 * nx + uvA2 * ny;
        const float gy = uvA1 * nx + uvA3 * ny;

        float hl = 0.0f;
        if (kfhZ > 0.0f) {
            const float e = kfh2Y + d;
            const float nd = -e;
            const float hw = fw * 0.5f;
            const bool skip = kfhFlag0 ? (e >= hw || cov >= 1.0f) : (e >= hw || kfhZ + hw <= nd);
            if (!skip) {
                float m, k2;
                if (kfhFlag0) {
                    m = 1.0f;
                    k2 = 1.0f - cov;
                } else {
                    const float ss = clampf(nd / kfhZ, 0.0f, 1.0f);
                    m = (1.0f - ss != 0.0f ? 0.25f : 0.0f) + 0.75f * (1.0f - ss);
                    k2 = clampf((e + kfhZ) / fw + 0.5f, 0.0f, 1.0f);
                }
                const float w = m * k2 * clampf(nd / fw + 0.5f, 0.0f, 1.0f);
                const float t = kfhX * nx + kfhY * ny;
                const float v1 = clampf((t - kfhW) * invKfhSp, 0.0f, 1.0f) * w;
                const float v2 = clampf((-t - kfhW) * invKfhSp, 0.0f, 1.0f) * w;
                hl = v1 / std::max(kfh2X * (1.0f - v1) + 1.0f, 1e-6f) +
                     v2 / std::max(kfh2X * (1.0f - v2) + 1.0f, 1e-6f);
            }
        }

        float rg = 0.0f;
        if (ring3 > 0.0f && (cov > 0.0f || ringMask < 1.0f)) {
            const float a1 = shape.evalLocal(px - centerX, py - centerY - ring0).x * invRing2;
            const float band = clampf(evalG(a1) - evalG(a1 + ring1 * invRing2), 0.0f, 1.0f);
            rg = ring3 * band * (1.0f + (cov - 1.0f) * ringMask);
        }

        float sh = 0.0f;
        if (shW > 0.0f) {
            const float sd = shape.evalLocal(px - centerX + shX, py - centerY - shY).x;
            sh = shW * evalG(sd * shZSqrt2);
        }

        if (cov <= 0.0f && sh < 1e-6f && hl < 1e-6f && rg < 1e-6f) return {0, 0, 0, 0};

        Vec3 face = {0, 0, 0};
        if (cov > 0.0f) {
            const float di = evalDisp(refr0, refr1, d);
            face = straight(sampler.mip(u + di * gx, v + di * gy,
                                        PyramidSampler::lodOf(blurAt(di + d))));
            if (fillOn) {
                const Vec4 f0 = sampler.mipPrecomputed(u + fillOx, v + fillOy, fillL0, fillL1, fillF);
                const Vec4 f1 = sampler.mipPrecomputed(u - fillOx, v - fillOy, fillL0, fillL1, fillF);
                const Vec3 bf = straight({0.5f * (f0.x + f1.x), 0.5f * (f0.y + f1.y),
                                          0.5f * (f0.z + f1.z), 0.5f * (f0.w + f1.w)});
                const Vec3 mixd = {
                        fill1 * std::max(face.x, bf.x) + fill2 * std::min(face.x, bf.x) +
                                fillKeep * face.x,
                        fill1 * std::max(face.y, bf.y) + fill2 * std::min(face.y, bf.y) +
                                fillKeep * face.y,
                        fill1 * std::max(face.z, bf.z) + fill2 * std::min(face.z, bf.z) +
                                fillKeep * face.z,
                };
                face = mix3(mixd, bf, fill3);
            }
            if (refrOpacity > 0.0f && invRefrTDen != 0.0f) {
                const float wr = clampf((d - refrT0) * invRefrTDen, 0.0f, 1.0f) * refrOpacity;
                if (wr > 0.0f) {
                    const float dout = evalDisp(refr2, refr3, d);
                    const Vec4 s2 = sampler.mip(u + dout * gx, v + dout * gy,
                                                PyramidSampler::lodOf(blurAt(dout + d)));
                    face.x += (s2.x - face.x) * wr;
                    face.y += (s2.y - face.y) * wr;
                    face.z += (s2.z - face.z) * wr;
                }
            }
            if (faceOpacity > 0.0f) {
                const Vec3 fm = faceMatrix(face);
                face = mix3(face, fm, faceOpacity);
            }
            if (bleedOn) {
                const float wb =
                        invBleedDen != 0.0f ? clampf((d - bleedMix0) * invBleedDen, 0.0f, 1.0f) : 0.0f;
                if (wb > 0.0f) {
                    const float db = evalDisp(bleed0, bleed1, d);
                    const Vec3 bm = mat3Mul(
                            bleedM, straight(sampler.mipPrecomputed(u + db * gx, v + db * gy,
                                                                    bleedL0, bleedL1, bleedFrac)));
                    const Vec3 bc = {bm.x + bleedB[0], bm.y + bleedB[1], bm.z + bleedB[2]};
                    const float lum =
                            clampf(face.x * 0.2125f + face.y * 0.7154f + face.z * 0.0721f, 0.0f, 1.0f);
                    float q = bleedDark0 * lum + bleedDark1;
                    q = q * q * wb;
                    q = q * q * bleedMix2;
                    face = mix3(face, bc, q);
                }
            }
        }

        const Vec4 shc = scale4(shadowCol, sh);
        Vec4 o = {shc.x + (face.x - shc.x) * cov, shc.y + (face.y - shc.y) * cov,
                  shc.z + (face.z - shc.z) * cov, shc.w + (1.0f - shc.w) * cov};
        if (rg != 0.0f) {
            const float invRg = 1.0f - rg;
            o.x *= invRg;
            o.y *= invRg;
            o.z *= invRg;
            o.w = o.w * invRg + rg;
        }
        if (hl > 1e-6f) {
            const float a = o.w;
            const Vec3 s0 = straight(sampler.lvl(0, u, v));
            Vec3 s1 = s0;
            if (faceOpacity > 0.0f) {
                Vec3 f2 = faceMatrix(s0);
                if (kfhFlag1) {
                    if (kfh2Z < 0.0f) {
                        f2 = {std::min(f2.x, s0.x), std::min(f2.y, s0.y), std::min(f2.z, s0.z)};
                    } else {
                        f2 = {std::max(f2.x, s0.x), std::max(f2.y, s0.y), std::max(f2.z, s0.z)};
                    }
                }
                s1 = mix3(s0, f2, faceOpacity * hl);
            }
            const float inv = 1.0f - a;
            const bool full = a >= 1.0f;
            const Vec3 c = full ? Vec3{o.x, o.y, o.z}
                                : Vec3{s1.x * inv + o.x, s1.y * inv + o.y, s1.z * inv + o.z};
            const Vec3 basec = full ? Vec3{0, 0, 0} : s0;
            const float bias = kfh2Z * hl;
            const Vec3 c2 = {(bias * (3.0f - 2.0f * c.x) + 1.0f) * c.x,
                             (bias * (3.0f - 2.0f * c.y) + 1.0f) * c.y,
                             (bias * (3.0f - 2.0f * c.z) + 1.0f) * c.z};
            const float na = inv * hl * kfh2W + a;
            const float invNa = 1.0f - na;
            o = {c2.x - invNa * basec.x, c2.y - invNa * basec.y, c2.z - invNa * basec.z, na};
        }
        return o;
    };

    const float invSx = 1.0f / total.getScaleX();
    const float invSy = 1.0f / total.getScaleY();
    const float tx = total.getTranslateX();
    const float ty = total.getTranslateY();
    const float duvx = uvA0 * invSx;
    const float duvy = uvA1 * invSx;

    VibrantParams tintVib, hlVib, glowVib;
    float tintFillOffset = 0.0f;
    if (args.hasTint) {
        tintFillOffset = static_cast<float>(args.tintFillOffset);
        tintVib.load(args.tintVibrant);
    }
    float hlDirX = 0, hlDirY = 0, hlCurv = 0, hlMaxH = 0;
    float hlH[4] = {}, hlS[4] = {}, hlA[4] = {};
    if (args.hasHl) {
        hlDirX = static_cast<float>(args.hlParams[0]);
        hlDirY = static_cast<float>(args.hlParams[1]);
        for (int i = 0; i < 4; ++i) {
            hlH[i] = static_cast<float>(args.hlParams[2 + i]);
            hlS[i] = static_cast<float>(args.hlParams[6 + i]);
            hlA[i] = static_cast<float>(args.hlParams[10 + i]);
        }
        hlCurv = static_cast<float>(args.hlParams[14]);
        hlMaxH = std::max(std::max(hlH[0], hlH[1]), std::max(hlH[2], hlH[3]));
        hlVib.load(args.hlVibrant);
    }
    const float glowOpacity = args.hasGlow ? static_cast<float>(args.glowOpacity) : 0.0f;
    if (args.hasGlow) glowVib.load(args.glowVibrant);

    auto evalKt = [&](float d, float fw) -> float {
        const float ga = d <= 0.0f ? 1.0f : (d >= 10.0f ? 0.0f : 1.0f - evalTintBezier(d * 0.1f));
        if (ga <= 0.0f) return 0.0f;
        return ga * clampf(0.5f - (d + tintFillOffset) / std::max(fw, 1e-4f), 0.0f, 1.0f);
    };
    auto evalKh = [&](float d, float nx, float ny, float fw) -> float {
        const float e = -d;
        if (e < -5.0f || e > hlMaxH + fw * 0.5f) return 0.0f;
        const float t = hlDirX * nx + hlDirY * ny;
        const float h = evalHlSch(evalHlBand(e, fw, hlH[0], hlS[0], t, hlCurv, false), hlA[0]) +
                        evalHlSch(evalHlBand(e, fw, hlH[2], hlS[2], t, 0.0f, true), hlA[1]) +
                        evalHlSch(evalHlBand(e, fw, hlH[1], hlS[1], -t, hlCurv, false), hlA[2]) +
                        evalHlSch(evalHlBand(e, fw, hlH[3], hlS[3], -t, 0.0f, true), hlA[3]);
        return clampf(h, 0.0f, 4.0f);
    };

    auto blitImage = [&](sk_sp<SkData> data, const SkIRect& bounds, SkBlendMode mode) -> bool {
        auto img = SkImages::RasterFromData(
                SkImageInfo::Make(bounds.width(), bounds.height(), kRGBA_8888_SkColorType,
                                  kPremul_SkAlphaType, parent->imageInfo().refColorSpace()),
                std::move(data), static_cast<size_t>(bounds.width()) * 4);
        if (!img) return false;
        SkPaint paint;
        paint.setBlendMode(mode);
        canvas->save();
        canvas->resetMatrix();
        canvas->drawImage(img, static_cast<float>(bounds.left()), static_cast<float>(bounds.top()),
                          SkSamplingOptions(), &paint);
        canvas->restore();
        return true;
    };

    if (args.fuse) {
        SkRect drawBounds = args.materialRect;
        drawBounds.join(args.layerRect);
        SkIRect bounds = total.mapRect(drawBounds).round();
        if (!bounds.intersect(canvas->getDeviceClipBounds()) || !bounds.intersect(devGlobalBounds) ||
            bounds.isEmpty())
            return true;

        const double* extra = args.matBuf + args.baseSize;
        const float bgMapX = static_cast<float>(extra[0]);
        const float bgMapY = static_cast<float>(extra[1]);
        const float bgMapZ = static_cast<float>(extra[2]);
        const float matL = static_cast<float>(extra[3]), matT = static_cast<float>(extra[4]),
                    matR = static_cast<float>(extra[5]), matB = static_cast<float>(extra[6]);
        const float layL = static_cast<float>(extra[7]), layT = static_cast<float>(extra[8]),
                    layR = static_cast<float>(extra[9]), layB = static_cast<float>(extra[10]);
        const float bgScaleX = sampler.lv[0][2] * bgMapZ;
        const float bgScaleY = sampler.lv[0][3] * bgMapZ;

        const int bw = bounds.width();
        const int bh = bounds.height();
        auto data = SkData::MakeUninitialized(static_cast<size_t>(bw) * bh * 4);
        auto* pixels = static_cast<uint32_t*>(data->writable_data());
        const float px0 = (static_cast<float>(bounds.left()) + 0.5f - tx) * invSx;

        for (int iy = bounds.top(); iy < bounds.bottom(); ++iy) {
            const float py = (static_cast<float>(iy) + 0.5f - ty) * invSy;
            const bool yInMat = py >= matT && py <= matB;
            const bool yInLay = py >= layT && py <= layB;
            float px = px0;
            float u = uvA0 * px0 + uvA2 * py + uvBx;
            float v = uvA1 * px0 + uvA3 * py + uvBy;
            uint32_t* outRow = pixels + static_cast<size_t>(iy - bounds.top()) * bw;

            for (int i = 0; i < bw; ++i, px += invSx, u += duvx, v += duvy) {
                const bool inMat = yInMat && px >= matL && px <= matR;
                const bool inLay = yInLay && px >= layL && px <= layR;
                if (!inMat && !inLay) {
                    outRow[i] = 0u;
                    continue;
                }
                const auto [d, nx, ny, owns] = shape.eval(px, py);
                if (owns < 0.5f) {
                    outRow[i] = 0u;
                    continue;
                }
                const float fw = (std::fabs(nx) + std::fabs(ny)) * pxUniform;
                const float kt = (args.hasTint && inLay) ? evalKt(d, fw) : 0.0f;
                const float kh = (args.hasHl && inLay) ? evalKh(d, nx, ny, fw) : 0.0f;

                Vec4 o = {0, 0, 0, 0};
                if (inMat) {
                    float cov = 0.0f;
                    o = evalMaterialPixel(px, py, d, nx, ny, fw, u, v, cov);
                } else if (kt <= 0.0f && kh <= 0.0f) {
                    outRow[i] = 0u;
                    continue;
                }
                if (kt > 0.0f || kh > 0.0f) {
                    o = {clampf(o.x, 0.0f, 1.0f), clampf(o.y, 0.0f, 1.0f), clampf(o.z, 0.0f, 1.0f),
                         clampf(o.w, 0.0f, 1.0f)};
                    Vec4 dst = o;
                    if (o.w < 1.0f) {
                        const Vec4 bg = bgView.sampleNearestClamp(u * bgScaleX + bgMapX,
                                                                  v * bgScaleY + bgMapY);
                        const float invA = 1.0f - o.w;
                        dst = {clampf(o.x + invA * bg.x, 0.0f, 1.0f),
                               clampf(o.y + invA * bg.y, 0.0f, 1.0f),
                               clampf(o.z + invA * bg.z, 0.0f, 1.0f),
                               clampf(o.w + invA * bg.w, 0.0f, 1.0f)};
                    }
                    if (kt > 0.0f) {
                        const Vec4 vt = tintVib.eval(dst, kt);
                        const float invVt = 1.0f - vt.w;
                        dst = {clampf(vt.x + invVt * dst.x, 0.0f, 1.0f),
                               clampf(vt.y + invVt * dst.y, 0.0f, 1.0f),
                               clampf(vt.z + invVt * dst.z, 0.0f, 1.0f),
                               clampf(vt.w + invVt * dst.w, 0.0f, 1.0f)};
                        o = o.w >= 1.0f ? dst
                                        : Vec4{vt.x + invVt * o.x, vt.y + invVt * o.y,
                                               vt.z + invVt * o.z, vt.w + invVt * o.w};
                    }
                    if (kh > 0.0f) {
                        const Vec4 vh = hlVib.eval(dst, kh);
                        const float invVh = 1.0f - vh.w;
                        const Vec4 base = o.w >= 1.0f ? dst : o;
                        o = {vh.x + invVh * base.x, vh.y + invVh * base.y, vh.z + invVh * base.z,
                             vh.w + invVh * base.w};
                    }
                }
                outRow[i] = packRGBA(o.x, o.y, o.z, o.w);
            }
        }
        if (!blitImage(std::move(data), bounds, SkBlendMode::kSrcOver)) return false;
    } else {
        // Unfused pass 1: kMaterialBody
        SkIRect matBounds = total.mapRect(args.materialRect).round();
        if (matBounds.intersect(canvas->getDeviceClipBounds()) &&
            matBounds.intersect(devGlobalBounds) && !matBounds.isEmpty()) {
            const int bw = matBounds.width();
            const int bh = matBounds.height();
            auto data = SkData::MakeUninitialized(static_cast<size_t>(bw) * bh * 4);
            auto* pixels = static_cast<uint32_t*>(data->writable_data());
            const float px0 = (static_cast<float>(matBounds.left()) + 0.5f - tx) * invSx;
            for (int iy = matBounds.top(); iy < matBounds.bottom(); ++iy) {
                const float py = (static_cast<float>(iy) + 0.5f - ty) * invSy;
                float px = px0;
                float u = uvA0 * px0 + uvA2 * py + uvBx;
                float v = uvA1 * px0 + uvA3 * py + uvBy;
                uint32_t* outRow = pixels + static_cast<size_t>(iy - matBounds.top()) * bw;
                for (int i = 0; i < bw; ++i, px += invSx, u += duvx, v += duvy) {
                    const auto [d, nx, ny, owns] = shape.eval(px, py);
                    if (owns < 0.5f) {
                        outRow[i] = 0u;
                        continue;
                    }
                    const float fw = (std::fabs(nx) + std::fabs(ny)) * pxUniform;
                    float cov = 0.0f;
                    const Vec4 o = evalMaterialPixel(px, py, d, nx, ny, fw, u, v, cov);
                    outRow[i] = packRGBA(o.x, o.y, o.z, o.w);
                }
            }
            if (!blitImage(std::move(data), matBounds, SkBlendMode::kSrcOver)) return false;
        }
    }

    // Vibrant layers: tint + highlight (when unfused) and optional interaction glow (both fused & unfused)
    if (runTint || runHl || runGlow) {
        SkIRect layBounds = total.mapRect(args.layerRect).round();
        if (!layBounds.intersect(canvas->getDeviceClipBounds()) ||
            !layBounds.intersect(devGlobalBounds) || layBounds.isEmpty())
            return true;
        SkPixmap topPm;
        PixmapView topView;
        if (!peekDst(topPm) || !topView.init(topPm)) return false;
        const int offX = devOffX;
        const int offY = devOffY;
        const SkIRect devLay = layBounds.makeOffset(-offX, -offY);
        if (devLay.left() < 0 || devLay.top() < 0 || devLay.right() > topView.width ||
            devLay.bottom() > topView.height)
            return false;

        const int bw = layBounds.width();
        const int bh = layBounds.height();
        auto data = SkData::MakeUninitialized(static_cast<size_t>(bw) * bh * 4);
        auto* pixels = static_cast<uint32_t*>(data->writable_data());
        const float px0 = (static_cast<float>(layBounds.left()) + 0.5f - tx) * invSx;

        for (int iy = layBounds.top(); iy < layBounds.bottom(); ++iy) {
            const float py = (static_cast<float>(iy) + 0.5f - ty) * invSy;
            float px = px0;
            const uint32_t* dstRow = topView.base + (iy - offY) * topView.stride + (layBounds.left() - offX);
            uint32_t* outRow = pixels + static_cast<size_t>(iy - layBounds.top()) * bw;
            for (int i = 0; i < bw; ++i, px += invSx) {
                const uint32_t rawDst = dstRow[i];
                const auto [d, nx, ny, owns] = shape.eval(px, py);
                if (owns < 0.5f) {
                    outRow[i] = rawDst;
                    continue;
                }
                const float fw = (std::fabs(nx) + std::fabs(ny)) * pxUniform;
                Vec4 dd = unpackRGBA(rawDst);
                bool changed = false;
                if (runTint) {
                    const float kt = evalKt(d, fw);
                    if (kt > 0.0f) {
                        const Vec4 vv = tintVib.eval(dd, kt);
                        const float inv = 1.0f - vv.w;
                        dd = {clampf(vv.x + inv * dd.x, 0.0f, 1.0f),
                              clampf(vv.y + inv * dd.y, 0.0f, 1.0f),
                              clampf(vv.z + inv * dd.z, 0.0f, 1.0f),
                              clampf(vv.w + inv * dd.w, 0.0f, 1.0f)};
                        changed = true;
                    }
                }
                if (runHl) {
                    const float kh = evalKh(d, nx, ny, fw);
                    if (kh > 0.0f) {
                        const Vec4 vv = hlVib.eval(dd, kh);
                        const float inv = 1.0f - vv.w;
                        dd = {clampf(vv.x + inv * dd.x, 0.0f, 1.0f),
                              clampf(vv.y + inv * dd.y, 0.0f, 1.0f),
                              clampf(vv.z + inv * dd.z, 0.0f, 1.0f),
                              clampf(vv.w + inv * dd.w, 0.0f, 1.0f)};
                        changed = true;
                    }
                }
                if (runGlow) {
                    const float cov = clampf(0.5f - d / std::max(fw, 1e-4f), 0.0f, 1.0f);
                    const float kg = clampf(cov * glowOpacity, 0.0f, 4.0f);
                    if (kg > 0.0f) {
                        const Vec4 vv = glowVib.eval(dd, kg);
                        const float inv = 1.0f - vv.w;
                        dd = {clampf(vv.x + inv * dd.x, 0.0f, 1.0f),
                              clampf(vv.y + inv * dd.y, 0.0f, 1.0f),
                              clampf(vv.z + inv * dd.z, 0.0f, 1.0f),
                              clampf(vv.w + inv * dd.w, 0.0f, 1.0f)};
                        changed = true;
                    }
                }
                outRow[i] = changed ? packRGBA(dd.x, dd.y, dd.z, dd.w) : rawDst;
            }
        }
        if (!blitImage(std::move(data), layBounds, SkBlendMode::kSrc)) return false;
    }

    return true;
}

}  // namespace raster_eval
}  // namespace peach_uikit_glass

#else
#define PEACH_CPU_GLASS_RASTER 0
#endif  // !defined(SK_GRAPHITE) && !defined(PEACH_NO_CPU_GLASS_RASTER)

#endif  // PEACH_PAINT_GLASS_MATERIAL_RASTER_H_
