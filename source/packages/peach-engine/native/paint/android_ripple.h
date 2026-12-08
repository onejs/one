/*
 * Copyright (C) 2021 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// android's patterned press ripple (RippleDrawable.STYLE_PATTERNED, the only
// style since api 31), derived from frameworks/base
// graphics/java/android/graphics/drawable/RippleShader.java and the draw in
// RippleDrawable.drawPatterned. the shader text is RippleShader's; the
// uniforms are set the way RippleShader's setters and hwui's
// AnimatedDrawables.h set them. javascript owns the parameters: the view
// size, the touch point, the truncated radius, the progress the ripple
// session animates and the noise phase.

#ifndef PEACH_PAINT_ANDROID_RIPPLE_H_
#define PEACH_PAINT_ANDROID_RIPPLE_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkM44.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkString.h"
#include "include/effects/SkRuntimeEffect.h"

#include <cmath>
#include <utility>

namespace peach_android_ripple {

constexpr const char* kShader = R"(
uniform vec2 in_origin;
uniform vec2 in_touch;
uniform float in_progress;
uniform float in_maxRadius;
uniform vec2 in_resolutionScale;
uniform vec2 in_noiseScale;
uniform float in_hasMask;
uniform float in_noisePhase;
uniform float in_turbulencePhase;
uniform vec2 in_tCircle1;
uniform vec2 in_tCircle2;
uniform vec2 in_tCircle3;
uniform vec2 in_tRotation1;
uniform vec2 in_tRotation2;
uniform vec2 in_tRotation3;
layout(color) uniform vec4 in_color;
layout(color) uniform vec4 in_sparkleColor;
uniform shader in_shader;
float triangleNoise(vec2 n) {
  n  = fract(n * vec2(5.3987, 5.4421));
  n += dot(n.yx, n.xy + vec2(21.5351, 14.3137));
  float xy = n.x * n.y;
  return fract(xy * 95.4307) + fract(xy * 75.04961) - 1.0;
}const float PI = 3.1415926535897932384626;

float threshold(float v, float l, float h) {
    return step(l, v) * (1.0 - step(h, v));
}
float sparkles(vec2 uv, float t) {
  float n = triangleNoise(uv);
  float s = 0.0;
  for (float i = 0; i < 4; i += 1) {
    float l = i * 0.1;
    float h = l + 0.05;
    float o = sin(PI * (t + 0.35 * i));
    s += threshold(n + o, l, h);
  }
  return saturate(s) * in_sparkleColor.a;
}
float softCircle(vec2 uv, vec2 xy, float radius, float blur) {
  float blurHalf = blur * 0.5;
  float d = distance(uv, xy);
  return 1. - smoothstep(1. - blurHalf, 1. + blurHalf, d / radius);
}
float softRing(vec2 uv, vec2 xy, float radius, float progress, float blur) {
  float thickness = 0.05 * radius;
  float currentRadius = radius * progress;
  float circle_outer = softCircle(uv, xy, currentRadius + thickness, blur);
  float circle_inner = softCircle(uv, xy, max(currentRadius - thickness, 0.),     blur);
  return saturate(circle_outer - circle_inner);
}
float subProgress(float start, float end, float progress) {
    float sub = clamp(progress, start, end);
    return (sub - start) / (end - start);
}
mat2 rotate2d(vec2 rad){
  return mat2(rad.x, -rad.y, rad.y, rad.x);
}
float circle_grid(vec2 resolution, vec2 coord, float time, vec2 center,
    vec2 rotation, float cell_diameter) {
  coord = rotate2d(rotation) * (center - coord) + center;
  coord = mod(coord, cell_diameter) / resolution;
  float normal_radius = cell_diameter / resolution.y * 0.5;
  float radius = 0.65 * normal_radius;
  return softCircle(coord, vec2(normal_radius), radius, radius * 50.0);
}
float turbulence(vec2 uv, float t) {
  const vec2 scale = vec2(0.8);
  uv = uv * scale;
  float g1 = circle_grid(scale, uv, t, in_tCircle1, in_tRotation1, 0.17);
  float g2 = circle_grid(scale, uv, t, in_tCircle2, in_tRotation2, 0.2);
  float g3 = circle_grid(scale, uv, t, in_tCircle3, in_tRotation3, 0.275);
  float v = (g1 * g1 + g2 - g3) * 0.5;
  return saturate(0.45 + 0.8 * v);
}
vec4 main(vec2 p) {
    float fadeIn = subProgress(0., 0.13, in_progress);
    float scaleIn = subProgress(0., 1.0, in_progress);
    float fadeOutNoise = subProgress(0.4, 0.5, in_progress);
    float fadeOutRipple = subProgress(0.4, 1., in_progress);
    vec2 center = mix(in_touch, in_origin, saturate(in_progress * 2.0));
    float ring = softRing(p, center, in_maxRadius, scaleIn, 1.);
    float alpha = min(fadeIn, 1. - fadeOutNoise);
    vec2 uv = p * in_resolutionScale;
    vec2 densityUv = uv - mod(uv, in_noiseScale);
    float turb = turbulence(uv, in_turbulencePhase);
    float sparkleAlpha = sparkles(densityUv, in_noisePhase) * ring * alpha * turb;
    float fade = min(fadeIn, 1. - fadeOutRipple);
    float waveAlpha = softCircle(p, center, in_maxRadius * scaleIn, 1.) * fade * in_color.a;
    vec4 waveColor = vec4(in_color.rgb * waveAlpha, waveAlpha);
    vec4 sparkleColor = vec4(in_sparkleColor.rgb * in_sparkleColor.a, in_sparkleColor.a);
    float mask = in_hasMask == 1. ? in_shader.eval(p).a > 0. ? 1. : 0. : 1.;
    return mix(waveColor, sparkleColor, sparkleAlpha) * mask;
})";

inline sk_sp<SkRuntimeEffect> effect() {
    static const auto compiled = SkRuntimeEffect::MakeForShader(SkString(kShader));
    return compiled.effect;
}

// RippleDrawable's DEFAULT_EFFECT_COLOR, 0x8dffffff
constexpr float kSparkleAlpha = 141.0f / 255.0f;

// draw the ripple onto `canvas`, whose local space puts the view's origin at
// (x, y), for a view `w` by `h` with `density` device pixels per unit: the
// circle of `radius` at the view's centre, filled with the shader in device
// pixels as android runs it, its uniforms at `progress` and `phase`. the touch
// point is view-local; the colour is unpremultiplied srgb. false when the
// effect or its shader could not be made and nothing drew
inline bool draw(SkCanvas* canvas, double x, double y, double w, double h, double touchX,
                 double touchY, double radius, double progress, double phase,
                 double density, float r, float g, float b, float a) {
    if (!canvas || !(w > 0) || !(h > 0) || !(radius > 0) || !(density > 0)) return false;
    const sk_sp<SkRuntimeEffect> made = effect();
    if (!made) return false;
    const double width = w * density;
    const double height = h * density;
    SkRuntimeShaderBuilder builder(made);
    builder.uniform("in_origin") = SkV2{static_cast<float>(width / 2), static_cast<float>(height / 2)};
    builder.uniform("in_touch") =
            SkV2{static_cast<float>(touchX * density), static_cast<float>(touchY * density)};
    builder.uniform("in_progress") = static_cast<float>(progress);
    builder.uniform("in_maxRadius") = static_cast<float>(radius * density * 2.3);
    builder.uniform("in_resolutionScale") =
            SkV2{static_cast<float>(1 / width), static_cast<float>(1 / height)};
    builder.uniform("in_noiseScale") =
            SkV2{static_cast<float>(2.1 / width), static_cast<float>(2.1 / height)};
    builder.uniform("in_hasMask") = 0.0f;
    // RippleShader.setNoisePhase
    builder.uniform("in_noisePhase") = static_cast<float>(phase * 0.001);
    builder.uniform("in_turbulencePhase") = static_cast<float>(phase);
    const double scale = 1.5;
    builder.uniform("in_tCircle1") =
            SkV2{static_cast<float>(scale * 0.5 + phase * 0.01 * std::cos(scale * 0.55)),
                 static_cast<float>(scale * 0.5 + phase * 0.01 * std::sin(scale * 0.55))};
    builder.uniform("in_tCircle2") =
            SkV2{static_cast<float>(scale * 0.2 + phase * -0.0066 * std::cos(scale * 0.45)),
                 static_cast<float>(scale * 0.2 + phase * -0.0066 * std::sin(scale * 0.45))};
    builder.uniform("in_tCircle3") =
            SkV2{static_cast<float>(scale + phase * -0.0066 * std::cos(scale * 0.35)),
                 static_cast<float>(scale + phase * -0.0066 * std::sin(scale * 0.35))};
    const double pi = 3.14159265358979323846;
    const double rotation1 = phase * pi * 0.0078125 + 1.7 * pi;
    const double rotation2 = phase * pi * -0.0078125 + 2 * pi;
    const double rotation3 = phase * pi * 0.0078125 + 2.75 * pi;
    builder.uniform("in_tRotation1") =
            SkV2{static_cast<float>(std::cos(rotation1)), static_cast<float>(std::sin(rotation1))};
    builder.uniform("in_tRotation2") =
            SkV2{static_cast<float>(std::cos(rotation2)), static_cast<float>(std::sin(rotation2))};
    builder.uniform("in_tRotation3") =
            SkV2{static_cast<float>(std::cos(rotation3)), static_cast<float>(std::sin(rotation3))};
    builder.uniform("in_color") = SkV4{r, g, b, a};
    builder.uniform("in_sparkleColor") = SkV4{1, 1, 1, kSparkleAlpha};
    const SkMatrix devicePixels =
            SkMatrix::Scale(static_cast<float>(1 / density), static_cast<float>(1 / density));
    sk_sp<SkShader> shader = builder.makeShader(&devicePixels);
    if (!shader) return false;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setShader(std::move(shader));
    canvas->save();
    canvas->translate(static_cast<float>(x), static_cast<float>(y));
    canvas->drawCircle(static_cast<float>(w / 2), static_cast<float>(h / 2),
                       static_cast<float>(radius), paint);
    canvas->restore();
    return true;
}

}  // namespace peach_android_ripple

#endif  // PEACH_PAINT_ANDROID_RIPPLE_H_
