export const fogWGSL = /* wgsl */ `
fn fogAmount(ray: vec3f, eye: vec3f, near: f32, fog: vec4f, time: f32) -> f32 {
  let distSq = dot(ray, ray);
  if (fog.y <= 0.0 && near > 0.0 && fog.x > near && distSq <= near * near) { return 0.0; }
  let distance = sqrt(distSq);
  let distant = smoothstep(near, fog.x, distance);
  if (fog.y <= 0.0) { return distant; }
  var opticalDepth = 0.0;
  for (var i = 0; i < 5; i++) {
    let p = eye + ray * (0.92 - f32(i) * 0.2);
    let wind = p.xz + vec2f(0.24, -0.13) * time;
    let first = sin(dot(wind, vec2f(0.31, 0.27)) + p.y * 0.16);
    let second = sin(dot(wind, vec2f(-0.68, 0.49)) + p.y * 0.36 + first);
    let height = max(0.0, p.y - fog.z + first * 2.2 + second * 0.85);
    opticalDepth += exp(-height * fog.w) * (0.66 + 0.23 * first + 0.11 * second);
  }
  return 1.0 - (1.0 - distant) * exp(-opticalDepth * distance * fog.y * 0.2);
}
`
