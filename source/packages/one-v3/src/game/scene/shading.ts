import tgpu from 'typegpu'
import * as d from 'typegpu/data'

/** RMS change in the unit normal per world unit, measured before the light loop. */
export const curvature = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f],
  d.f32,
)`(world: vec3f, normal: vec3f) -> f32 {
  let dx = dpdx(world);
  let dy = dpdy(world);
  let nx = dpdx(normal);
  let ny = dpdy(normal);
  return sqrt((dot(nx, nx) + dot(ny, ny)) / max(dot(dx, dx) + dot(dy, dy), 1e-16));
}`

/** Clamped cosine integrated against an RGB parabolic kernel of the given half-width. */
export const diffuseProfile = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f],
  d.vec3f,
)`(cosine: vec3f, width: vec3f) -> vec3f {
  let w = saturate(width);
  let x = saturate(1.0 - abs(cosine) / max(w, vec3f(1e-6)));
  let edge = w * x * x * x * (4.0 - x) * 0.0625;
  // the second moment of 3(1-t²)/4 on [-1,1] is 1/5. normalize integrated flux.
  return (max(cosine, vec3f(0.0)) + edge) / (1.0 + 0.2 * w * w);
}`

/** One GGX reflection lobe with correlated Smith visibility, including the light cosine. */
export const ggx = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f, d.vec3f, d.f32, d.vec3f],
  d.vec3f,
)`(normal: vec3f, view: vec3f, light: vec3f, roughness: f32, f0: vec3f) -> vec3f {
  let nl = saturate(dot(normal, light));
  let nv = saturate(dot(normal, view));
  if (nl <= 0.0 || nv <= 0.0) { return vec3f(0.0); }
  let h = normalize(view + light);
  let nh = saturate(dot(normal, h));
  let vh = saturate(dot(view, h));
  let r = clamp(roughness, 0.04, 1.0);
  let a2 = r * r * r * r;
  let d = (1.0 - nh * nh) + nh * nh * a2;
  let distribution = a2 / (3.14159265 * d * d);
  let v = nl * sqrt(nv * nv * (1.0 - a2) + a2);
  let l = nv * sqrt(nl * nl * (1.0 - a2) + a2);
  let fresnel = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
  return fresnel * (distribution * 0.5 * nl / (v + l));
}`
