#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSamplingOptions.h"
#include "include/effects/SkRuntimeEffect.h"

namespace peach_paint {

inline sk_sp<SkShader> cssCircleBlur(SkPoint center, float radius, float sigma, SkColor4f color) {
    constexpr float minSigma = .025f, maxSigma = 1.5f;
    constexpr int width = 768, height = 128;
    constexpr float reach = 7;
    const float relativeSigma = sigma / radius;
    if (!(relativeSigma >= minSigma && relativeSigma <= maxSigma)) return nullptr;

    static const auto profile = []() -> sk_sp<SkShader> {
        constexpr int samples = 96;
        constexpr double step = (std::numbers::pi / 2) / samples;
        std::array<uint8_t, width * height> pixels;
        for (int row = 0; row < height; ++row) {
            const double sigma = minSigma * std::pow(maxSigma / minSigma, double(row) / (height - 1));
            const double erfScale = 1 / (std::numbers::sqrt2 * sigma);
            std::array<double, samples> right, mass;
            for (int sample = 0; sample < samples; ++sample) {
                // integrate the gaussian over horizontal chords of the unit disk.
                const double theta = step * (sample + .5);
                const double y = std::sin(theta) / sigma;
                right[sample] = std::cos(theta) * erfScale;
                mass[sample] = std::exp(-y * y / 2) * std::cos(theta) * step /
                               (sigma * std::sqrt(2 * std::numbers::pi));
            }
            for (int col = 0; col < width; ++col) {
                const double x = col * reach * erfScale / (width - 1);
                double coverage = 0;
                for (int sample = 0; sample < samples; ++sample)
                    coverage += (std::erf(right[sample] - x) + std::erf(right[sample] + x)) * mass[sample];
                pixels[row * width + col] = std::lround(255 * std::clamp(coverage, 0.0, 1.0));
            }
        }
        const auto info = SkImageInfo::MakeA8(width, height);
        const auto image = SkImages::RasterFromPixmapCopy(SkPixmap(info, pixels.data(), width));
        return image ? image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                        SkSamplingOptions(SkFilterMode::kLinear)) : nullptr;
    }();
    static const auto effect = SkRuntimeEffect::MakeForShader(SkString(R"(
        uniform shader profile;
        uniform float2 center;
        uniform float radialScale;
        uniform float row;
        layout(color) uniform half4 tint;
        half4 main(float2 p) {
            half a = profile.eval(float2(.5 + length(p - center) * radialScale, row)).a * tint.a;
            return half4(tint.rgb * a, a);
        }
    )")).effect;
    if (!effect || !profile) return nullptr;
    SkRuntimeShaderBuilder shader(effect);
    shader.child("profile") = profile;
    shader.uniform("center") = SkV2{center.x(), center.y()};
    shader.uniform("radialScale") = (width - 1) / (radius * reach);
    shader.uniform("row") = .5f + (height - 1) * std::log(relativeSigma / minSigma) /
                                 std::log(maxSigma / minSigma);
    shader.uniform("tint") = color;
    return shader.makeShader();
}

}
