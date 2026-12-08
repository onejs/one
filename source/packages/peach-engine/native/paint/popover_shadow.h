#ifndef PEACH_PAINT_POPOVER_SHADOW_H_
#define PEACH_PAINT_POPOVER_SHADOW_H_

// the refraction path's box shadow of a popover card joined to its arrow. it
// reads the one popover outline (continuous_shape.h) and casts its gaussian
// as the uikit material does, its footprint cut out as RCTBoxShadow.mm does.

#include "glass_material.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/effects/SkRuntimeEffect.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace peach_popover_shadow {

constexpr const char* kProgram = R"(
uniform float2 center;
uniform float2 halfSize;
uniform float radius;
uniform float4 arrowBase;
uniform float4 arrowProfile;
uniform float4 shadow;
uniform float2 band;
uniform float px;

// core animation's gaussian edge, as glass_material.h G casts its shadow
float edge(float x) {
  float t = clamp(x * 0.70710678 * 0.25 + 0.5, 0, 1) * 4 - 2;
  float t2 = t * t;
  float p = ((0.0029544830322265625 * t2 - 0.034454345703125) * t2 + 0.168212890625) * t2 - 0.560546875;
  return p * t + 0.5;
}

float outline(float2 p, float2 extent, float r, float4 base) {
  return popoverShapeSdf(p, extent, r, base, arrowProfile).x;
}

half4 main(float2 coord) {
  float2 p = coord - center;
  float footprint = outline(p, halfSize, radius, arrowBase);
  // the spread grows the card and carries the arrow out with its edge
  float2 spread = shadow.zw;
  float2 grown = halfSize + spread;
  if (min(grown.x, grown.y) <= 0) return half4(0);
  float2 outward = arrowBase.zw;
  float4 base = float4(arrowBase.xy + outward * dot(abs(outward), spread), outward);
  float r = clamp(radius + min(spread.x, spread.y), 0, min(grown.x, grown.y));
  float d = outline(p - float2(0, shadow.x), grown, r, base);
  float sigma = max(shadow.y, 1e-4);
  float a = band.x > 0
      ? edge((d - band.x * 0.5) / sigma) - edge((d + band.x * 0.5) / sigma)
      : edge(d / sigma);
  return half4(0, 0, 0, band.y * clamp(a, 0, 1) * clamp(footprint / px + 0.5, 0, 1));
}
)";

inline sk_sp<SkRuntimeEffect> effect() {
    static const sk_sp<SkRuntimeEffect> compiled = peach_uikit_glass::compile(
            std::string(peach_uikit_glass::kContinuousSdf) + peach_uikit_glass::kPopoverShapeSdf +
                    kProgram,
            false);
    return compiled;
}

// v: the corner radii, opacity, sigma, offset y, spread x and y and stroke, as
// drawShadow reads them; arrow: its base in box coordinates, outward
// direction, depth, tip and join radii and pinned corner
inline void draw(SkCanvas* canvas, double x, double y, double w, double h, const double* v,
                 const double* arrow) {
    const auto shader = effect();
    if (!shader) return;
    const SkMatrix m = canvas->getTotalMatrix();
    const double scale = std::sqrt(std::fabs(m.getScaleX() * m.getScaleY() -
                                             m.getSkewX() * m.getSkewY()));
    const double hx = w / 2, hy = h / 2;
    const float uniforms[] = {
            static_cast<float>(x + hx), static_cast<float>(y + hy),
            static_cast<float>(hx), static_cast<float>(hy),
            static_cast<float>(std::min({std::max({v[0], v[1], v[2], v[3]}), hx, hy})),
            static_cast<float>(arrow[0] - hx), static_cast<float>(arrow[1] - hy),
            static_cast<float>(arrow[2]), static_cast<float>(arrow[3]),
            static_cast<float>(arrow[4]), static_cast<float>(arrow[5]),
            static_cast<float>(arrow[6]), static_cast<float>(arrow[7]),
            static_cast<float>(v[6]), static_cast<float>(v[5]),
            static_cast<float>(v[7]), static_cast<float>(v[8]),
            static_cast<float>(v[9]), static_cast<float>(v[4]),
            static_cast<float>(scale > 0 ? 1 / scale : 1)};
    SkPaint paint;
    paint.setShader(shader->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)), nullptr, 0));
    const double reach = arrow[4] + std::max(v[7], v[8]) + 3 * v[5] + v[9] + 1;
    canvas->drawRect(SkRect::MakeLTRB(static_cast<float>(x - reach),
                                      static_cast<float>(y - reach + std::min(0.0, v[6])),
                                      static_cast<float>(x + w + reach),
                                      static_cast<float>(y + h + reach + std::max(0.0, v[6]))),
                     paint);
}

}  // namespace peach_popover_shadow

#endif
