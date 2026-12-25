#include "filter_ops.h"
#include "paint_facts.h"
#include "wireframe.h"
#include "include/core/SkBlender.h"
#include "include/core/SkPaint.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "../pointer_lane.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"

namespace peach_filter_ops {
namespace {
void scaled(float out[20], double r, double g, double b, double a) {
    std::fill(out, out + 20, 0.0f);
    out[0] = static_cast<float>(r);
    out[6] = static_cast<float>(g);
    out[12] = static_cast<float>(b);
    out[18] = static_cast<float>(a);
}

void mixed(float out[20], const double target[20], double n) {
    static const double identity[20] = {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0};
    for (int i = 0; i < 20; i++) out[i] = static_cast<float>(identity[i] * (1 - n) + target[i] * n);
}
}  // namespace

// the filter effects spec's matrices for each value op
int readCssFilter(std::string_view source, double* output) {
  constexpr std::pair<std::string_view, Code> codes[]{
      {"blur", kBlur}, {"brightness", kBrightness}, {"contrast", kContrast},
      {"opacity", kOpacity}, {"invert", kInvert}, {"grayscale", kGrayscale},
      {"saturate", kSaturate}, {"sepia", kSepia}, {"hue-rotate", kHueRotate},
      {"drop-shadow", kDropShadow}, {"-peach-wireframe", kWireframe}};
  int opCount = 0;
  while (!source.empty() && opCount < kMaxOps) {
    const auto open = source.find('(');
    if (open == std::string_view::npos) break;
    const auto type = source.substr(0, open);
    if (type == "url") {
      size_t end = open + 1;
      while (end < source.size() && source[end] != ')') {
        if (source[end] == '\\' && end + 1 < source.size()) ++end;
        ++end;
      }
      if (end == source.size()) break;
      source.remove_prefix(end + 1);
      if (source.starts_with(' ')) source.remove_prefix(1);
      continue;
    }
    const auto close = source.find(')', open);
    if (close == std::string_view::npos) break;
    const auto code = std::find_if(std::begin(codes), std::end(codes),
        [&](const auto& pair) { return pair.first == type; });
    const std::string argCopy(source.substr(open + 1, close - open - 1));
    const char* argument = argCopy.c_str();
    const char* limit = argument + argCopy.size();
    char* end = nullptr;
    const double amount = std::strtod(argument, &end);
    if (end > limit) break;
    const std::string_view unit(end, limit - end);
    source.remove_prefix(close + 1);
    if (source.starts_with(' ')) source.remove_prefix(1);
    if (!output || code == std::end(codes) || !std::isfinite(amount)) continue;
    double* op = output + opCount * kStride;
    std::fill_n(op, kStride, 0);
    op[0] = code->second;
    if (code->second == kDropShadow) {
      if (end == argument) continue;
      op[1] = amount;
      int parameter = 2;
      for (; parameter < 8 && end < limit && *end == ' '; ++parameter) {
        const char* start = end + 1;
        op[parameter] = std::strtod(start, &end);
        if (end == start || end > limit || !std::isfinite(op[parameter])) break;
      }
      if (parameter == 8 && end == limit && op[3] >= 0) ++opCount;
      continue;
    }
    double value = amount;
    if (code->second == kHueRotate) {
      constexpr double pi = 3.14159265358979323846;
      if (unit == "deg") value *= pi / 180;
      else if (unit == "grad") value *= pi / 200;
      else if (unit == "turn") value *= 2 * pi;
      else if (unit != "rad" && value != 0) continue;
    } else if (code->second == kBlur) {
      if (value < 0 || (unit != "px" && value != 0)) continue;
    } else {
      if (unit == "%") value /= 100;
      else if (!unit.empty()) continue;
      if (value < 0) continue;
      if (end == argument) value = 1;
    }
    op[1] = code->second == kOpacity || code->second == kInvert
        ? std::clamp(value, 0.0, 1.0) : value;
    ++opCount;
  }
  return opCount;
}

bool colorMatrix(const double* op, float out[20]) {
    if (!op || !out || !std::isfinite(op[0])) return false;
    const int code = static_cast<int>(op[0]);
    const double n = op[1];
    if (code != kMatrix && code != kMultiply && !std::isfinite(n)) return false;
    switch (code) {
        case kMatrix:
            for (int i = 0; i < 20; i++) {
                if (!std::isfinite(op[1 + i])) return false;
                out[i] = static_cast<float>(op[1 + i]);
            }
            return true;
        case kBrightness: scaled(out, n, n, n, 1); return true;
        case kOpacity: scaled(out, 1, 1, 1, n); return true;
        case kLuma:
            // the color's own alpha is lost (ran ios 27: white at half opacity is as opaque as white)
            std::fill_n(out, 20, 0.0f);
            out[15] = 0.2126f, out[16] = 0.7152f, out[17] = 0.0722f;
            return true;
        case kMultiply:
            if (!std::isfinite(op[1]) || !std::isfinite(op[2]) || !std::isfinite(op[3]) ||
                !std::isfinite(op[4]))
                return false;
            scaled(out, op[1], op[2], op[3], op[4]);
            return true;
        case kContrast:
            scaled(out, n, n, n, 1);
            out[4] = out[9] = out[14] = static_cast<float>((1 - n) * 0.5);
            return true;
        case kInvert:
            scaled(out, 1 - 2 * n, 1 - 2 * n, 1 - 2 * n, 1);
            out[4] = out[9] = out[14] = static_cast<float>(n);
            return true;
        case kGrayscale: {
            const double r = 0.2126, g = 0.7152, b = 0.0722;
            const double gray[20] = {r, g, b, 0, 0, r, g, b, 0, 0, r, g, b, 0, 0, 0, 0, 0, 1, 0};
            mixed(out, gray, std::min(1.0, std::max(0.0, n)));
            return true;
        }
        case kSaturate: {
            const double r = 0.213, g = 0.715, b = 0.072, s = n;
            const double m[20] = {r + (1 - r) * s, g - g * s, b - b * s, 0, 0,
                                  r - r * s, g + (1 - g) * s, b - b * s, 0, 0,
                                  r - r * s, g - g * s, b + (1 - b) * s, 0, 0,
                                  0, 0, 0, 1, 0};
            for (int i = 0; i < 20; i++) out[i] = static_cast<float>(m[i]);
            return true;
        }
        case kSepia: {
            const double sepia[20] = {0.393, 0.769, 0.189, 0, 0, 0.349, 0.686, 0.168, 0, 0,
                                      0.272, 0.534, 0.131, 0, 0, 0, 0, 0, 1, 0};
            mixed(out, sepia, std::min(1.0, std::max(0.0, n)));
            return true;
        }
        case kHueRotate: {
            const double c = std::cos(n), s = std::sin(n);
            const double m[20] = {
                    0.213 + 0.787 * c - 0.213 * s, 0.715 - 0.715 * c - 0.715 * s,
                    0.072 - 0.072 * c + 0.928 * s, 0, 0,
                    0.213 - 0.213 * c + 0.143 * s, 0.715 + 0.285 * c + 0.140 * s,
                    0.072 - 0.072 * c - 0.283 * s, 0, 0,
                    0.213 - 0.213 * c - 0.787 * s, 0.715 - 0.715 * c + 0.715 * s,
                    0.072 + 0.928 * c + 0.072 * s, 0, 0,
                    0, 0, 0, 1, 0};
            for (int i = 0; i < 20; i++) out[i] = static_cast<float>(m[i]);
            return true;
        }
    }
    return false;
}

sk_sp<SkColorFilter> canvasColorFilter(const double* op) {
  if (!op || !std::isfinite(op[0])) return nullptr;
  switch (static_cast<int>(op[0])) {
    case kGamma:
      return op[1] == 1 ? SkColorFilters::SRGBToLinearGamma() : SkColorFilters::LinearToSRGBGamma();
    case kAlphaMultiply:
    case kAlphaThreshold: {
      const SkColor4f color{float(op[1]), float(op[2]), float(op[3]), float(op[4])};
      if (static_cast<int>(op[0]) == kAlphaMultiply)
        return SkColorFilters::Blend(color, nullptr, SkBlendMode::kSrcIn);
      const auto rgba = color.premul();
      const float low = op[5], high = op[6];
      static const auto effect = SkRuntimeEffect::MakeForColorFilter(SkString(R"(
        uniform float2 limits;
        uniform float4 tint;
        half4 main(half4 c) {
          return c.a >= limits.x && c.a <= limits.y ? half4(tint) : half4(0);
        }
      )")).effect;
      const float values[] = {low, high, rgba.fR, rgba.fG, rgba.fB, rgba.fA};
      return effect ? effect->makeColorFilter(SkData::MakeWithCopy(values, sizeof(values))) : nullptr;
    }
    case kPremultipliedMatrix: {
      float matrix[20];
      std::copy_n(op + 1, 20, matrix);
      static const auto effect = SkRuntimeEffect::MakeForColorFilter(SkString(R"(
        uniform float4 red, green, blue, alpha, bias;
        half4 main(half4 c) {
          float4 p = float4(c);
          float4 result = float4(dot(red,p), dot(green,p), dot(blue,p), dot(alpha,p)) + bias;
          float a = clamp(result.a, 0.0, 1.0);
          return half4(clamp(result.rgb, 0.0, a), a);
        }
      )")).effect;
      float values[20];
      for (int row = 0; row < 4; ++row) {
        std::copy_n(matrix + row * 5, 4, values + row * 4);
        values[16 + row] = matrix[row * 5 + 4];
      }
      return effect ? effect->makeColorFilter(SkData::MakeWithCopy(values, sizeof(values))) : nullptr;
    }
    default: return nullptr;
  }
}

SkRuntimeEffect* backdropBlurNormalizationEffect() {
    static const auto effect = SkRuntimeEffect::MakeForColorFilter(SkString(
            "half4 main(half4 c) { return c.a > 0.0 ? half4(c.rgb / c.a, 1.0) : half4(0.0); }"))
                                       .effect;
    return effect.get();
}

std::optional<DeviceBlurTransform> deviceBlurTransform(const SkMatrix& transform) {
    SkMatrix inverse;
    if (transform.hasPerspective() ||
        (transform.getSkewX() == 0 && transform.getSkewY() == 0) || !transform.invert(&inverse))
        return std::nullopt;
    const auto [sx, sy] = deviceBlurScale(transform.getScaleX(), transform.getSkewX(),
                                         transform.getSkewY(), transform.getScaleY());
    return DeviceBlurTransform{inverse, sx, sy};
}

sk_sp<SkImageFilter> shapeStyleShadow(const double* op, const sk_sp<SkImageFilter>& shape) {
    const float sigma = op[3] > 0 ? static_cast<float>(op[3] / 2) : 0;
    const SkColor4f color{static_cast<float>(op[4]), static_cast<float>(op[5]),
                          static_cast<float>(op[6]), static_cast<float>(op[7])};
    auto shadow = SkImageFilters::DropShadowOnly(static_cast<float>(op[1]), static_cast<float>(op[2]),
                                                 sigma, sigma, color.toSkColor(), shape);
    float mask[20];
    scaled(mask, 0, 0, 0, 255);
    auto filled = SkImageFilters::ColorFilter(SkColorFilters::Matrix(mask), shape);
    return SkImageFilters::Blend(SkBlendMode::kSrcOut, std::move(filled), std::move(shadow));
}

// core animation weights a blur's edges by the samples inside its bounds: blurring
// premultiplied opaque pixels with kdecal gives (sum w*rgb, sum w). an opaque swiftui blur
// ends the same way, with nothing translucent left (ran ios 27)
sk_sp<SkImageFilter> normalizeBlur(sk_sp<SkImageFilter> blurred) {
    static const sk_sp<SkColorFilter> normalize = []() -> sk_sp<SkColorFilter> {
        auto* effect = backdropBlurNormalizationEffect();
        return effect ? effect->makeColorFilter(nullptr) : nullptr;
    }();
    return blurred && normalize ? SkImageFilters::ColorFilter(normalize, std::move(blurred)) : blurred;
}

sk_sp<SkImageFilter> filter(const double* op, sk_sp<SkImageFilter> input, float sx, float sy,
                            double laneSigma, bool backdrop) {
    if (!op || !std::isfinite(op[0])) return input;
    switch (static_cast<int>(op[0])) {
        case kBlur: {
            // a filter blur's length is the gaussian's standard deviation
            const double sigma = op[1] < 0 ? laneSigma : op[1];
            if (!std::isfinite(sigma) || sigma <= 0 || !std::isfinite(sx) || !std::isfinite(sy) ||
                sx < 0 || sy < 0) return input;
            const float s = static_cast<float>(sigma);
            if (s * sx < 0.05f && s * sy < 0.05f) return input;
            sk_sp<SkImageFilter> blurred =
                    SkImageFilters::Blur(s * sx, s * sy, SkTileMode::kDecal, std::move(input));
            return backdrop ? normalizeBlur(std::move(blurred)) : blurred;
        }
        case kOpaqueBlur: {
            if (!std::isfinite(op[1]) || !(op[1] > 0)) return input;
            const float s = static_cast<float>(op[1]);
            return normalizeBlur(SkImageFilters::Blur(s, s, SkTileMode::kDecal, std::move(input)));
        }
        case kDropShadow: {
            if (!std::isfinite(op[1]) || !std::isfinite(op[2]) || !std::isfinite(op[3]) ||
                !std::isfinite(op[4]) || !std::isfinite(op[5]) || !std::isfinite(op[6]) ||
                !std::isfinite(op[7]))
                return input;
            // the blur radius takes box-shadow's sigma, half of it
            const float sigma = op[3] > 0 ? static_cast<float>(op[3] / 2) : 0;
            const SkColor4f color{static_cast<float>(op[4]), static_cast<float>(op[5]),
                                  static_cast<float>(op[6]), static_cast<float>(op[7])};
            const float x = static_cast<float>(op[1]), y = static_cast<float>(op[2]);
            const double rawOptions = op[kDropShadowOptions];
            const auto options =
                std::isfinite(rawOptions) && rawOptions >= 0 ? static_cast<unsigned>(rawOptions) : 0u;
            const auto flags = options & 0xffff;
            const bool inner = op[kDropShadowInset] != 0;
            if (inner || flags) {
                const bool inverted = inner || (flags & 4);
                const float alpha = 1 - float((options >> 16) & 255) / 255;
                auto mask = input;
                if (inverted && alpha > 0 && alpha < 1) {
                    float matrix[20];
                    scaled(matrix, 0, 0, 0, 1 / alpha);
                    mask = SkImageFilters::ColorFilter(SkColorFilters::Matrix(matrix), input);
                }
                const float blur = inner ? 2 * sigma : sigma;
                auto shadow = SkImageFilters::DropShadowOnly(x, y, blur, blur,
                    inverted ? SkColors::kWhite : color, nullptr, mask);
                if (inverted) {
                    auto ink = color;
                    ink.fA *= alpha;
                    auto out = SkColorFilters::Blend(ink, nullptr, SkBlendMode::kSrcOut);
                    shadow = SkImageFilters::ColorFilter(std::move(out), std::move(shadow));
                }
                if (inner) {
                    if (alpha == 1)
                        return SkImageFilters::Blend(SkBlendMode::kSrcATop, std::move(input), std::move(shadow));
                    shadow = SkImageFilters::Blend(SkBlendMode::kSrcIn, std::move(mask), std::move(shadow));
                } else if (flags & 2) return shadow;
                else if (!(flags & 1)) std::swap(shadow, input);
                if (!(flags >> 8) || !(flags & 1))
                    return SkImageFilters::Blend(SkBlendMode::kSrcOver, std::move(input), std::move(shadow));
                SkPaint paint;
                if (!peach_paint::setViewBlend(paint, flags >> 8)) return nullptr;
                return SkImageFilters::Blend(paint.refBlender(), std::move(input), std::move(shadow));
            }
            if (op[kDropShadowKnockout] != 0) {
                return SkImageFilters::Blend(SkBlendMode::kSrcOver, shapeStyleShadow(op, input), std::move(input));
            }
            return SkImageFilters::DropShadow(x, y, sigma, sigma, color.toSkColor(), std::move(input));
        }
        case kGamma:
        case kAlphaMultiply:
        case kAlphaThreshold:
        case kPremultipliedMatrix:
            return SkImageFilters::ColorFilter(canvasColorFilter(op), std::move(input));
        case kWireframe: {
            // the wireframe mode's post-process over one node, in its light palette, with
            // lines that scale with the node
            const auto effect = peach_wireframe::effect(0);
            if (!effect) return input;
            SkRuntimeEffectBuilder builder(effect);
            builder.uniform("px") = 1.f;
            builder.uniform("ink") = SkV4{0.235f, 0.235f, 0.235f, 1};
            builder.uniform("paper") = SkV4{0.965f, 0.965f, 0.972f, 1};
            builder.uniform("mode") = static_cast<float>(op[1]);
            builder.uniform("edgeLo") = 0.35f;
            builder.uniform("edgeHi") = 0.9f;
            return SkImageFilters::RuntimeShader(builder, 4.f, "src", std::move(input));
        }
        case kMetal: {
            // a colorEffect replaces its content with the compositor's output
            // for this paint, placed over the view's local rect; a prewarm
            // walk, before any output, records it over a transparent shader
            if (op[1] == 0) return input;
            sk_sp<SkShader> shader;
            if (SkImage* image = peach::lanePointer<SkImage>(op[2])) {
                const double scale = std::isfinite(op[3]) && op[3] > 0 ? 1 / op[3] : 1;
                const SkMatrix local = SkMatrix::MakeAll(
                        static_cast<float>(scale), 0, static_cast<float>(op[4] + op[6]), 0,
                        static_cast<float>(scale), static_cast<float>(op[5] + op[7]), 0, 0, 1);
                shader = image->makeShader(SkTileMode::kDecal, SkTileMode::kDecal,
                                           SkSamplingOptions(SkFilterMode::kNearest, SkMipmapMode::kNone),
                                           &local);
            } else {
                shader = SkShaders::Color(SkColor4f{0, 0, 0, 0}, SkColorSpace::MakeSRGB());
            }
            sk_sp<SkImageFilter> metal = SkImageFilters::Shader(std::move(shader));
            return input ? SkImageFilters::Compose(std::move(metal), std::move(input)) : metal;
        }
    }
    float matrix[20];
    if (!colorMatrix(op, matrix)) return input;
    return SkImageFilters::ColorFilter(SkColorFilters::Matrix(matrix), std::move(input));
}

}  // namespace peach_filter_ops
