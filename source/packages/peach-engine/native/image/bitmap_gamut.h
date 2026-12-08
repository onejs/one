#pragma once

#include "include/core/SkColorSpace.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace peach {

struct GamutLookupTables {
    float srgbToLinear[256];
    uint8_t srgbBins[4096];
    float nextSrgbByte[256];
    float p3ToSrgb[9];
    float srgbToP3[9];
};

inline uint8_t sampleSrgbByte(float lin, const float* sqrtLut) {
    if (!(lin > 0.0f)) return 0;
    if (lin >= 1.0f) return 255;
    if (lin <= 0.0031308f) return static_cast<uint8_t>(lin * (12.92f * 255.0f) + 0.5f);
    const float pos = std::sqrt(lin) * 4096.0f;
    const int idx = static_cast<int>(pos);
    if (idx >= 4096) return 255;
    const float frac = pos - static_cast<float>(idx);
    const float s = sqrtLut[idx] + (sqrtLut[idx + 1] - sqrtLut[idx]) * frac;
    return static_cast<uint8_t>(s + 0.5f);
}

inline const GamutLookupTables& bitmapGamutTables() {
    static const GamutLookupTables tables = [] {
        GamutLookupTables t{};
        for (int i = 0; i < 256; ++i) {
            const double x = i / 255.0;
            t.srgbToLinear[i] = static_cast<float>(
                x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4));
        }
        std::vector<float> samples(4097);
        for (int i = 0; i <= 4096; ++i) {
            const double u = i / 4096.0;
            const double lin = u * u;
            const double s = lin <= 0.0031308
                ? lin * 12.92
                : 1.055 * std::pow(lin, 1.0 / 2.4) - 0.055;
            samples[i] = static_cast<float>(std::clamp(s, 0.0, 1.0) * 255.0);
        }
        // positive float bit patterns increase in numeric order. find the first float that
        // rounds to each byte with the sampled transfer curve.
        for (unsigned value = 0; value < 255; ++value) {
            uint32_t lo = 0, hi = std::bit_cast<uint32_t>(1.0f);
            while (hi - lo > 1) {
                const uint32_t mid = lo + (hi - lo) / 2;
                if (sampleSrgbByte(std::bit_cast<float>(mid), samples.data()) <= value) lo = mid;
                else hi = mid;
            }
            t.nextSrgbByte[value] = std::bit_cast<float>(hi);
        }
        t.nextSrgbByte[255] = 2.0f;
        // the steepest part of the curve rises 12.92 * 255 / 4096 < 1 byte per bin.
        unsigned low = 0;
        for (unsigned bin = 0; bin < 4096; ++bin) {
            if (float(bin) / 4096.0f >= t.nextSrgbByte[low]) ++low;
            t.srgbBins[bin] = static_cast<uint8_t>(low);
        }
        const auto invert3x3 = [](const skcms_Matrix3x3& m) {
            double out[9];
            const double v[3][3] = {
                {m.vals[0][0], m.vals[0][1], m.vals[0][2]},
                {m.vals[1][0], m.vals[1][1], m.vals[1][2]},
                {m.vals[2][0], m.vals[2][1], m.vals[2][2]},
            };
            const double c00 = v[1][1] * v[2][2] - v[1][2] * v[2][1];
            const double c01 = -(v[1][0] * v[2][2] - v[1][2] * v[2][0]);
            const double c02 = v[1][0] * v[2][1] - v[1][1] * v[2][0];
            const double det = v[0][0] * c00 + v[0][1] * c01 + v[0][2] * c02;
            const double invDet = 1.0 / det;
            out[0] = c00 * invDet;
            out[1] = -(v[0][1] * v[2][2] - v[0][2] * v[2][1]) * invDet;
            out[2] = (v[0][1] * v[1][2] - v[0][2] * v[1][1]) * invDet;
            out[3] = c01 * invDet;
            out[4] = (v[0][0] * v[2][2] - v[0][2] * v[2][0]) * invDet;
            out[5] = -(v[0][0] * v[1][2] - v[0][2] * v[1][0]) * invDet;
            out[6] = c02 * invDet;
            out[7] = -(v[0][0] * v[2][1] - v[0][1] * v[2][0]) * invDet;
            out[8] = (v[0][0] * v[1][1] - v[0][1] * v[1][0]) * invDet;
            return std::array<double, 9>{
                out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7], out[8]};
        };
        const auto mul3x3 = [](const std::array<double, 9>& a, const skcms_Matrix3x3& b, float out[9]) {
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    out[r * 3 + c] = static_cast<float>(
                        a[r * 3 + 0] * b.vals[0][c] +
                        a[r * 3 + 1] * b.vals[1][c] +
                        a[r * 3 + 2] * b.vals[2][c]);
                }
            }
        };
        mul3x3(invert3x3(SkNamedGamut::kSRGB), SkNamedGamut::kDisplayP3, t.p3ToSrgb);
        mul3x3(invert3x3(SkNamedGamut::kDisplayP3), SkNamedGamut::kSRGB, t.srgbToP3);
        return t;
    }();
    return tables;
}

inline uint8_t encodeLinearToSrgbByte(float lin, const GamutLookupTables& tables) {
    if (!(lin > 0.0f)) return 0;
    if (lin >= 1.0f) return 255;
    const auto low = tables.srgbBins[static_cast<unsigned>(lin * 4096.0f)];
    return static_cast<uint8_t>(low + (lin >= tables.nextSrgbByte[low]));
}

// converts premultiplied 8-bit rows between sRGB and Display P3 (gamut 1: sRGB to P3, otherwise
// P3 to sRGB), reading and writing RGBA or BGRA. opaque rows ignore their alpha byte and write 255.
// translucent pixels go through skia in one batch per bitmap, and a translucent pixel equal to the
// one before it copies that result: shadows, fills and material backdrops repeat one color.
inline bool convertBitmapGamut(uint8_t* dst, size_t dstRow, const uint8_t* src, size_t srcRow,
        int width, int height, double gamut, bool opaque = false, bool sourceBgra = false,
        bool targetBgra = false) {
    const auto& t = bitmapGamutTables();
    const float* m = gamut == 1 ? t.srgbToP3 : t.p3ToSrgb;
    const float m00 = m[0], m01 = m[1], m02 = m[2];
    const float m10 = m[3], m11 = m[4], m12 = m[5];
    const float m20 = m[6], m21 = m[7], m22 = m[8];
    const float* toLin = t.srgbToLinear;
    const auto columns = static_cast<size_t>(width);
    const int sr = sourceBgra ? 2 : 0, sb = sourceBgra ? 0 : 2;
    const int dr = targetBgra ? 2 : 0, db = targetBgra ? 0 : 2;
    std::vector<uint32_t> translucent;
    std::vector<std::pair<uint8_t*, uint32_t>> targets;
    uint32_t last = 0;
    for (int y = 0; y < height; ++y) {
        const auto* srcLine = src + static_cast<size_t>(y) * srcRow;
        auto* dstLine = dst + static_cast<size_t>(y) * dstRow;
        for (size_t i = 0; i < columns; ++i) {
            const auto* sp = srcLine + i * 4;
            auto* dp = dstLine + i * 4;
            const uint8_t a = opaque ? 255 : sp[3];
            if (a == 255) {
                // preserve the input pixel before an in-place conversion overwrites it.
                uint32_t sourcePixel;
                std::memcpy(&sourcePixel, sp, 4);
                const float r = toLin[sp[sr]], g = toLin[sp[1]], b = toLin[sp[sb]];
                dp[dr] = encodeLinearToSrgbByte(m00 * r + m01 * g + m02 * b, t);
                dp[1] = encodeLinearToSrgbByte(m10 * r + m11 * g + m12 * b, t);
                dp[db] = encodeLinearToSrgbByte(m20 * r + m21 * g + m22 * b, t);
                dp[3] = 255;
                uint32_t converted;
                std::memcpy(&converted, dp, 4);
                while (i + 1 < columns) {
                    uint32_t next;
                    std::memcpy(&next, srcLine + (i + 1) * 4, 4);
                    if (next != sourcePixel) break;
                    std::memcpy(dstLine + (++i) * 4, &converted, 4);
                }
            } else if (a == 0) {
                dp[0] = dp[1] = dp[2] = dp[3] = 0;
            } else {
                uint32_t pixel;
                std::memcpy(&pixel, sp, 4);
                if (translucent.empty() || pixel != last) translucent.push_back(last = pixel);
                targets.emplace_back(dp, static_cast<uint32_t>(translucent.size() - 1));
            }
        }
    }
    if (translucent.empty()) return true;
    const auto srgb = SkColorSpace::MakeSRGB();
    const auto p3 = SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB, SkNamedGamut::kDisplayP3);
    const auto count = static_cast<int>(translucent.size());
    const auto srcInfo = SkImageInfo::Make(count, 1,
        sourceBgra ? kBGRA_8888_SkColorType : kRGBA_8888_SkColorType, kPremul_SkAlphaType,
        gamut == 1 ? srgb : p3);
    const auto dstInfo = srcInfo.makeColorType(
        targetBgra ? kBGRA_8888_SkColorType : kRGBA_8888_SkColorType)
        .makeColorSpace(gamut == 1 ? p3 : srgb);
    std::vector<uint32_t> converted(translucent.size());
    const size_t bytes = translucent.size() * 4;
    if (!SkPixmap(srcInfo, translucent.data(), bytes).readPixels(dstInfo, converted.data(), bytes))
        return false;
    for (const auto& [dp, index] : targets) std::memcpy(dp, &converted[index], 4);
    return true;
}

}  // namespace peach
