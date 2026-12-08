export const viewPointWGSL = /* wgsl */ `
fn viewPoint(ndc: vec2f, depth: f32, xy: vec4f, z: vec4f, ortho: bool) -> vec3f {
  if (ortho) { return vec3f(ndc / xy.xy, (z.w - depth) / z.z); }
  let ray = (ndc + xy.zw) / xy.xy;
  let distance = z.w / min(-0.000001, depth + z.z - dot(z.xy, ray));
  return vec3f(ray * distance, distance);
}
`
