export const liquidShadeWGSL = /* wgsl */ `
fn shade(rgb: vec3f, alpha: f32, in: VertexOut, normal: vec3f, view: vec3f) -> vec4f {
  let size = vec2f(textureDimensions(opaqueColor));
  let p = vec2i(in.clip.xy);
  let front = 1.0 / in.clip.w;
  let behind = viewDepth(textureLoad(opaqueDepth, p, 0));
  let path = max(0.0, behind - front) * length(in.world - eyePosition()) / max(front, 0.01);
  let thickness = path * abs(view.y);
  let right = normalize(vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x));
  let warp = vec2f(dot(normal.xz, right.xz), dot(normal.xz, vec2f(-right.z, right.x)));
  let uv = in.clip.xy / size;
  let bend = clamp(uv + warp * min(0.045, path * 0.011), vec2f(0.0), vec2f(1.0));
  let sampleAt = vec2i(min(bend * size, size - 1.0));
  let safe = viewDepth(textureLoad(opaqueDepth, sampleAt, 0)) >= front - 0.07;
  let under = textureSampleLevel(opaqueColor, reflectionSampler, select(uv, bend, safe), 0.0).rgb;
  let absorb = exp(-vec3f(0.68, 0.27, 0.14) * min(path, 40.0));
  let transmitted = mix(finish(rgb, in.world), under, absorb);
  let glint = applyReflection(transmitted, in.world, normal, view);
  let scale = frame.displayParams.x;
  let foam = liquidSurface(vec4f(glint / scale, 1.0), in.world, normal, view, frame.camera.w, thickness);
  return vec4f(foam.rgb * scale, foam.a);
}
`
