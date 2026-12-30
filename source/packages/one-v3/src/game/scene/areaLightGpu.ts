export const areaLightWGSL = /* wgsl */ `
fn rectangleLight(light: GpuLight, world: vec3f, albedo: vec3f, n: vec3f, view: vec3f,
    roughness: f32, metalness: f32) -> vec3f {
  let q = light.dirInner;
  let width = bitcast<f32>(light.outerKindShadowLayers.x);
  let height = bitcast<f32>(light.outerKindShadowLayers.z);
  let right = vec3f(1.0, 0.0, 0.0) + 2.0 * cross(q.xyz, cross(q.xyz, vec3f(1.0, 0.0, 0.0)) + q.w * vec3f(1.0, 0.0, 0.0));
  let up = vec3f(0.0, 1.0, 0.0) + 2.0 * cross(q.xyz, cross(q.xyz, vec3f(0.0, 1.0, 0.0)) + q.w * vec3f(0.0, 1.0, 0.0));
  let center = light.posRange.xyz - world;
  let normal = cross(right, up);
  let twoSided = light.outerKindShadowLayers.y == 3u;
  let planeDistance = -dot(center, normal);
  let facing = select(planeDistance, abs(planeDistance), twoSided);
  if (facing <= 0.0) { return vec3f(0.0); }

  let range = light.posRange.w;
  let window = max(0.0, 1.0 - pow(length(center) / range, 4.0));
  let flux = light.colorIntensity.rgb * (light.colorIntensity.w * window * window / (9.0 * PI * select(1.0, 2.0, twoSided)));
  let patchRadiusSq = (width * width + height * height) / 9.0;
  let dx = right * (width * (2.0 / 3.0));
  let dy = up * (height * (2.0 / 3.0));
  var sum = vec3f(0.0);
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let offset = center + f32(x) * dx + f32(y) * dy;
      let distSq = max(dot(offset, offset), 0.0001);
      let l = offset * inverseSqrt(distSq);
      let patchRoughness = pow(clamp(pow(roughness, 4.0) + 0.25 * patchRadiusSq / distSq, 0.0, 1.0), 0.25);
      let lux = flux * (facing * inverseSqrt(distSq) / (distSq + patchRadiusSq));
      sum += shadeLight(albedo, n, view, l, lux, 1.0, patchRoughness, metalness, world);
    }
  }
  return sum;
}
`
