#ifndef PEACH_CORE_STYLE_FILTER_RECIPE_H_
#define PEACH_CORE_STYLE_FILTER_RECIPE_H_

#include <array>
#include <cmath>

namespace peach_filter_ops {

enum Code {
  kBlur = 0,
  kMatrix = 1,
  kLuma = 2,
  kBrightness = 3,
  kContrast = 4,
  kOpacity = 5,
  kInvert = 6,
  kGrayscale = 7,
  kSaturate = 8,
  kSepia = 9,
  kHueRotate = 10,
  kMultiply = 11,
  kDropShadow = 12,
  kOpaqueBlur = 13,
  kMetal = 14,
  kAlphaMultiply = 15,
  kAlphaThreshold = 16,
  kPremultipliedMatrix = 17,
  kGamma = 18,
  kWireframe = 19,
  kCodeCount,
};

constexpr int kStride = 21;
constexpr int kDropShadowInset = 8;
constexpr int kDropShadowKnockout = 9;
constexpr int kDropShadowOptions = 10;
constexpr int kMaxOps = 32;
// paint parameters use light rgba. color operations carry dark rgba after them.
constexpr int kStyleStride = kStride + 4;
using Recipe = std::array<double, kStyleStride>;

inline std::array<float, 2> deviceBlurScale(float xx, float xy, float yx, float yy) {
  return {std::hypot(xx, yx), std::hypot(xy, yy)};
}

}  // namespace peach_filter_ops

#endif
