import { fogWGSL } from './fog'

/** materials mix fog into the light they write; these find how much, and take it back out */
export const opaqueFogWGSL = /* wgsl */ `
${fogWGSL.replace('fogAmount', 'scene_fogAmount')}
fn scene_mistAt(at: vec2i, z: f32, region: vec4f, inverse: mat4x4f, eye: vec3f, colorNear: vec4f, fog: vec4f, time: f32) -> f32 {
  // the sky mixes in its own, and a scene may have none
  if (z >= 1.0 || (fog.y <= 0.0 && fog.x <= colorNear.w)) { return 0.0; }
  let ndc = (vec2f(at) + 0.5 - region.xy) / region.zw * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let world = inverse * vec4f(ndc, z, 1.0);
  return scene_fogAmount(world.xyz / world.w - eye, eye, colorNear.w, fog, time);
}

fn scene_withoutFog(lit: vec4f, fogLight: vec3f, mist: f32) -> vec4f {
  // the format has too few bits left to recover light from thicker fog
  let taken = min(0.9, mist);
  return vec4f(max(vec3f(0.0), lit.rgb - fogLight * taken) / (1.0 - taken), lit.a);
}
`
