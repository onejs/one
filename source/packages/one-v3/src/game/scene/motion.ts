import tgpu from 'typegpu'
import * as d from 'typegpu/data'

const hash2 = /* @__PURE__ */ tgpu.fn([d.vec2f], d.f32)`(p: vec2f) -> f32 {
  let q = fract(vec3f(p.x, p.y, p.x) * 0.1031);
  let v = q + dot(q, q.yzx + 33.33);
  return fract((v.x + v.y) * v.z);
}`

const valueNoise2 = /* @__PURE__ */ tgpu.fn([d.vec2f], d.f32)`(p: vec2f) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let u = f * f * (3.0 - 2.0 * f);
  return mix(
    mix(hash2(i), hash2(i + vec2f(1.0, 0.0)), u.x),
    mix(hash2(i + vec2f(0.0, 1.0)), hash2(i + vec2f(1.0, 1.0)), u.x),
    u.y,
  );
}`.$uses({ hash2 })

/**
 * Multi-frequency world-space wind displacement for foliage, grass, cloth, and flags.
 * `weight` scales the bend from anchor (0) to tip (1).
 */
export const windSway = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.f32, d.vec2f, d.f32, d.f32, d.f32],
  d.vec3f,
)`(world: vec3f, weight: f32, direction: vec2f, strength: f32, gustiness: f32, time: f32) -> vec3f {
  let dirLen = max(length(direction), 1e-4);
  let dir = direction / dirLen;
  let perp = vec2f(-dir.y, dir.x);
  let phase = dot(world.xz, dir) * 0.35 - time * (1.4 + strength * 0.6);
  let gust = 0.5 + 0.5 * valueNoise2(world.xz * 0.08 - dir * time * (0.45 + strength * 0.2));
  let primary = sin(phase) * (0.65 + gustiness * gust) + 0.35 * sin(phase * 2.13 + world.y * 0.8);
  let flutter = sin(dot(world, vec3f(3.7, 5.1, 4.3)) - time * 5.8) * 0.14;
  let w2 = weight * weight;
  let lateral = dir * (primary * strength * w2) + perp * (flutter * strength * weight);
  let droop = -0.22 * strength * abs(primary) * w2;
  return vec3f(lateral.x, droop, lateral.y);
}`.$uses({ valueNoise2 })

/**
 * Drifting two-octave cloud shadow transmittance projected along `sunDir` onto `world`.
 * Returns 1.0 in clear sun and drops smoothly toward `1.0 - coverage` under passing cloud banks.
 */
export const cloudShadow = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f, d.vec2f, d.f32, d.f32],
  d.f32,
)`(world: vec3f, sunDir: vec3f, windOffset: vec2f, coverage: f32, softness: f32) -> f32 {
  if (coverage <= 0.001 || sunDir.y <= 0.02) { return 1.0; }
  let skyHeight = 140.0;
  let proj = world.xz + sunDir.xz * (skyHeight / max(sunDir.y, 0.12));
  let uv = proj * 0.011 + windOffset;
  let coarse = valueNoise2(uv);
  let detail = valueNoise2(uv * 2.45 + vec2f(7.3, -4.1));
  let density = coarse * 0.72 + detail * 0.28;
  let edge = clamp(softness, 0.05, 0.45);
  let threshold = 1.0 - clamp(coverage, 0.0, 0.95) * 0.85;
  let mask = smoothstep(threshold - edge, threshold + edge, density);
  return 1.0 - mask * clamp(coverage, 0.0, 0.85) * 0.55;
}`.$uses({ valueNoise2 })

const causticWave = /* @__PURE__ */ tgpu.fn(
  [d.vec2f, d.f32],
  d.f32,
)`(p: vec2f, time: f32) -> f32 {
  let a = sin(p.x * 2.1 + time * 1.35 + sin(p.y * 1.7 - time * 0.9));
  let b = cos(p.y * 2.3 - time * 1.15 + cos(p.x * 1.9 + time * 1.05));
  let c = sin((p.x + p.y) * 1.65 + time * 0.85);
  let ridge = 1.0 - abs(a * b * 0.7 + c * 0.3);
  return pow(clamp(ridge, 0.0, 1.0), 5.0);
}`

/**
 * Animated sun-projected dual-layer water caustics with subtle chromatic dispersion.
 * Add to diffuse/emissive underwater, on pool floors, riverbeds, and wet walls.
 */
export const waterCaustics = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f, d.vec3f, d.f32, d.f32],
  d.vec3f,
)`(world: vec3f, normal: vec3f, sunDir: vec3f, time: f32, scale: f32) -> vec3f {
  let ndl = max(dot(normal, sunDir), 0.0);
  if (ndl <= 0.01) { return vec3f(0.0); }
  let proj = (world.xz - sunDir.xz * (world.y / max(sunDir.y, 0.15))) * max(scale, 0.1);
  let shift = vec2f(0.045, -0.032);
  let r = 0.6 * causticWave(proj + shift, time) + 0.4 * causticWave(proj * 1.55 - shift, -time * 0.8);
  let g = 0.6 * causticWave(proj, time) + 0.4 * causticWave(proj * 1.55, -time * 0.8);
  let b = 0.6 * causticWave(proj - shift, time) + 0.4 * causticWave(proj * 1.55 + shift, -time * 0.8);
  return vec3f(r, g, b) * ndl;
}`.$uses({ causticWave })

/**
 * Procedural world-space micro-grain normal perturbation and micro-roughness delta
 * with automatic screen-derivative anti-aliasing so distant surfaces never shimmer.
 * Returns `vec4f(perturbedNormal.xyz, roughnessDelta)`.
 */
export const microGrain = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f, d.f32, d.f32],
  d.vec4f,
)`(world: vec3f, normal: vec3f, scale: f32, strength: f32) -> vec4f {
  let p = world * max(scale, 0.1);
  let foot = max(length(dpdx(p)), length(dpdy(p)));
  let fade = clamp(1.0 - smoothstep(0.35, 1.4, foot), 0.0, 1.0) * strength;
  if (fade <= 0.001) { return vec4f(normal, 0.0); }
  let gx = sin(p.x * 2.31 + cos(p.y * 1.93 - p.z * 2.17));
  let gy = sin(p.y * 2.47 + cos(p.z * 2.09 - p.x * 1.83));
  let gz = sin(p.z * 2.19 + cos(p.x * 2.27 - p.y * 1.97));
  let g = vec3f(gx, gy, gz);
  let tangentGrad = g - normal * dot(g, normal);
  let perturbed = normalize(normal + tangentGrad * (fade * 0.18));
  let roughDelta = (gx * gy * 0.5 + gz * 0.5) * (fade * 0.09);
  return vec4f(perturbed, roughDelta);
}`

/**
 * Reoriented Normal Mapping (RNM): combines a tangent-space detail normal (`[-1, 1]` or `[0, 1]` decoded)
 * onto a base tangent-space normal without flattening detail.
 */
export const blendDetailNormal = /* @__PURE__ */ tgpu.fn(
  [d.vec3f, d.vec3f, d.f32],
  d.vec3f,
)`(base: vec3f, detail: vec3f, strength: f32) -> vec3f {
  let s = clamp(strength, 0.0, 2.0);
  let t = vec3f(base.xy, base.z + 1.0);
  let u = vec3f(-detail.xy * s, detail.z);
  return normalize(t * dot(t, u) - u * t.z);
}`
