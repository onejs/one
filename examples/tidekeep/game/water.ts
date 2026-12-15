import { GPU, Scene } from 'one/game'

const coastDistance = GPU.fn([GPU.vec2f], GPU.f32)`(p: vec2f) -> f32 {
  let hex = max(abs(p.y), max(abs(0.8660254 * p.x + 0.5 * p.y), abs(0.8660254 * p.x - 0.5 * p.y)));
  return hex - 9.77 + 0.12 * sin(1.38 * p.x + 1.03 * p.y);
}`

const shorePhase = GPU.fn(
  [GPU.vec2f, GPU.f32, GPU.f32],
  GPU.f32,
)`(p: vec2f, coast: f32, time: f32) -> f32 {
  let depth = max(0.08, 0.40 + 0.22 * coast);
  let travel = (sqrt(depth) - sqrt(0.40)) * 2.90;
  let bend = 0.51 * sin(dot(p, vec2f(0.42, -0.66))) + 0.24 * sin(dot(p, vec2f(1.1, 0.7)));
  return (travel + time) * 2.94 + bend;
}`

export const oceanShoal = GPU.fn(
  [GPU.vec3f, GPU.f32],
  GPU.vec3f,
)`(world: vec3f, time: f32) -> vec3f {
  let shore = coastDistance(world.xz);
  let swell = mix(0.10, 1.0, smoothstep(0.4, 6.8, shore));
  let chop = mix(0.24, 1.0, smoothstep(0.1, 4.5, shore));
  let shoaling = smoothstep(-0.95, 0.6, shore) * (1.0 - smoothstep(2.6, 5.8, shore));
  if (shoaling == 0.0) { return vec3f(swell, chop, 0.0); }
  let phase = shorePhase(world.xz, shore, time);
  let front = max(0.0, cos(phase + 0.36 * sin(phase)));
  let height = 0.32 * pow(front, 5.0) - 0.069 * sin(phase + 0.4);
  let sets = 0.61 + 0.39 * sin(phase * 0.27 + world.x * 0.17 - world.z * 0.23);
  return vec3f(swell, chop, height * shoaling * sets);
}`.$uses({ coastDistance, shorePhase })

const hash22 = GPU.fn([GPU.vec2f], GPU.vec2f)`(p: vec2f) -> vec2f {
  let f = fract(vec3f(p.x, p.y, p.x) * vec3f(0.1031, 0.1030, 0.0973));
  let q = f + dot(f, f.yzx + 31.32);
  return fract((q.xx + q.yz) * q.zy);
}`

const foamLace = GPU.fn([GPU.vec2f], GPU.f32)`(p: vec2f) -> f32 {
  let base = floor(p);
  let at = fract(p);
  var first = 4.0;
  var next = 4.0;
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let cell = vec2f(f32(x), f32(y));
      let point = cell + hash22(base + cell) - at;
      let d = dot(point, point);
      next = min(next, max(d, first));
      first = min(first, d);
    }
  }
  return next - first;
}`.$uses({ hash22 })

export const oceanSurface = GPU.fn(
  [GPU.vec4f, GPU.vec3f, GPU.vec3f, GPU.vec3f, GPU.f32, GPU.f32],
  GPU.vec4f,
)`(color: vec4f, world: vec3f, normal: vec3f, view: vec3f, time: f32, depth: f32) -> vec4f {
  let shore = coastDistance(world.xz);
  let pixel = min(0.25, length(fwidth(world.xz)) * 5.0);
  if (depth > 2.5 || shore > 6.0) { return color; }
  let phase = shorePhase(world.xz, shore, time);
  let peel = sin(world.x * 2.04 + world.z * 1.21 + sin(world.z * 1.73) + phase * 0.26);
  let crest = smoothstep(0.79 + 0.12 * peel, 0.999, cos(phase - 0.13));
  let wake = clamp(exp(-fract((phase - 0.3) / 6.2831853) * 5.9) * 1.18, 0.0, 1.0);
  let runup = (1.0 - smoothstep(0.027, 0.27, depth)) * smoothstep(0.003, 0.021, depth);
  let breakZone = smoothstep(0.31, 0.61, depth) * (1.0 - smoothstep(0.9, 1.63, depth));
  let patches = sin(world.x * 1.17 - world.z * 0.82 + sin(world.x * 0.61 + world.z * 1.45));
  let peelMask = smoothstep(-0.88, 0.35, patches + peel * 0.28);
  let wash = runup * (0.15 + 0.85 * wake) + breakZone * (crest * 0.72 + wake * 0.16) * peelMask;
  if (wash < 0.025) { return color; }
  let flow = normalize(world.xz + vec2f(0.001)) * (time * 0.53 + 0.071 * sin(phase));
  let uv = (world.xz + flow) * vec2f(10.3, 12.5);
  let curl = vec2f(sin(uv.y * 1.5 + phase + sin(uv.x * 0.7)), cos(uv.x * 1.2 - phase + sin(uv.y * 0.88))) * 0.43
    + vec2f(sin(uv.y * 0.65 + uv.x * 0.33), cos(uv.x * 0.71 - uv.y * 0.31)) * 1.15;
  let lace = foamLace(uv * 0.65 + curl);
  let grain = foamLace(uv * 1.9 - curl);
  let laceWidth = (0.051 + crest * 0.105 + wash * 0.057) * (0.69 + 0.62 * smoothstep(0.01, 0.22, grain));
  let bubbles = 1.0 - smoothstep(laceWidth - pixel * 0.38, laceWidth + 0.13 + pixel, lace);
  let liquidFilm = wash * (bubbles * 0.63 + crest * 0.32 + (1.0 - smoothstep(0.03, 0.17, grain)) * 0.10);
  // foam is the lit water made bright, so it glows by day and falls dark with the night
  let light = min(1.0, dot(color.rgb, vec3f(0.3, 0.6, 0.1)) * 6.0);
  let froth = (vec3f(0.35, 0.45, 0.43) + vec3f(0.35, 0.36, 0.33) * crest) * (0.08 + 0.92 * light);
  return vec4f(mix(color.rgb, froth, min(0.89, liquidFilm)), color.a);
}`.$uses({ coastDistance, shorePhase, foamLace })

export const seabedCaustics = GPU.fn(
  [Scene.SurfaceInput],
  Scene.Surface,
)`(input: SurfaceInput) -> Surface {
  let p = input.world.xz;
  let shell = sin(p.y * 1.87 + sin(p.x * 1.7 + p.y * 0.2)) * sin(p.x * 3.1 - p.y * 1.4);
  let ripple = sin(p.x * 13.1 + p.y * 9.6 + 2.7 * shell);
  let grains = (sin(p.x * 42.1 - p.y * 20.0) + sin(p.y * 54.3 + p.x * 13.7)) * 0.037;
  let bed = input.color.rgb * (0.79 + 0.15 * ripple + grains + 0.19 * shell);
  let warp = p * 3.7 + vec2f(sin(p.y * 1.21 + p.x * 0.7), cos(p.x * 0.75 - p.y * 1.39)) * 1.3;
  let light = vec3f(dot(warp, vec2f(0.95, 0.31)), dot(warp, vec2f(-0.48, 0.87)), dot(warp, vec2f(0.11, -0.99)));
  let curvature = sin(light + sin(light.yzx * 0.59) * 0.65 - input.time * vec3f(2.4, 2.8, 2.05));
  let lens = (1.0 - dot(curvature, vec3f(0.84, 0.55, 0.71))) + 0.76 * curvature.x * curvature.y;
  let width = 0.064 + fwidth(lens);
  let focus = (1.0 - smoothstep(0.0, width, abs(lens))) * (0.064 / width);
  let shelf = exp(-max(0.0, -input.world.y) * 0.78);
  return Surface(vec4f(bed + vec3f(0.19, 0.28, 0.21) * focus * shelf, input.color.a), input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`.$uses({ Surface: Scene.Surface, SurfaceInput: Scene.SurfaceInput })
