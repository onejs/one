#include <metal_stdlib>
#include <SwiftUI/SwiftUI_Metal.h>
using namespace metal;

[[ stitchable ]] half4 waveLab(float2 p, SwiftUI::Layer layer, float t, float strength,
                                float mode, float2 touch, float age, float trails, half4 tint) {
  float phase = p.y * .039 + sin(p.x * .021 + t) - t * 2.8;
  float2 delta = p - touch;
  float radius = length(delta);
  float front = (radius - age * 260.) / 45.;
  float envelope = exp(-front * front - age * (2.5 - trails));
  float ring = envelope * sin(radius * .07 - age * 18.);
  float2 bend = float2(sin(phase + .8) * 5., sin(phase) * 10.) +
                delta / max(radius, 1.) * ring * 8.;
  float wave = mode == 1. ? 0. : .65 + strength * .35;
  half4 color = layer.sample(p - wave * bend);
  half crest = half(max(pow(.5 + .5 * cos(phase), 5.) * .32, envelope * .75) * wave);
  color.rgb *= mix(half3(1.), tint.rgb, crest);
  if (mode > 0.) {
    float density = smoothstep(-.6, .96, sin(p.y * .042 + sin(p.x * .012 - t * .35) - t * .45));
    half light = smoothstep(.27h, .72h, dot(color.rgb, half3(.2126, .7152, .0722)));
    color.rgb = mix(color.rgb, half3(.87,.91,.98) * color.a, half(density * (.22 + strength * .48)) * light);
  }
  return color;
}
