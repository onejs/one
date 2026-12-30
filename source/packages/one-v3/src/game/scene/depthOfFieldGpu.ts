import { viewPointWGSL } from './screenDepth'

export const depthOfFieldWGSL = /* wgsl */ `
${viewPointWGSL}

fn dofIgn(pixel: vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(pixel, vec2f(0.06711056, 0.00583715))));
}

fn focusRadius(pixel: vec2i, extent: vec2f) -> f32 {
  let sampleDepth = textureLoad(depth, pixel, 0);
  let ndc = ((vec2f(pixel) + 0.5 - frame.region.xy) / frame.region.zw) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let distance = viewPoint(ndc, sampleDepth, frame.timeWeight, vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w), frame.params.z > 0.0).z;
  let focus = frame.params.x;
  let aperture = frame.params.y;
  let magnification = frame.timeWeight.y * 0.5 * frame.region.w;
  let radius = aperture * magnification * (1.0 - focus / max(distance, 0.001)) / focus;
  return clamp(radius, -extent.x, extent.y);
}

@fragment fn depthOfField(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = vec2i(position.xy);
  let center = textureLoad(source, pixel, 0);
  let origin = frame.region.xy;
  let size = frame.region.zw;
  if (any(position.xy < origin) || any(position.xy >= origin + size)) { return center; }

  let limit = min(32.0, 0.06 * min(size.x, size.y));
  let circle = focusRadius(pixel, vec2f(limit));
  let search = max(2.0, mix(abs(circle), limit, 0.25));
  let spin = dofIgn(floor(position.xy)) * 6.2831853;
  var sum = center;
  var weight = 1.0;
  for (var i = 0u; i < 24u; i++) {
    let angle = f32(i) * 2.39996323 + spin;
    let radius = search * sqrt((f32(i) + 0.5) / 24.0);
    let offset = vec2f(cos(angle), sin(angle)) * radius;
    let at = vec2i(clamp(position.xy + offset, origin, origin + size - 1.0));
    let neighbor = focusRadius(at, vec2f(limit));
    let coverage = select(max(0.0, circle), -neighbor, neighbor < 0.0);
    let visible = circle >= 0.0 || neighbor <= circle + 0.5;
    let baseTap = select(0.0, smoothstep(radius - 1.0, radius + 1.0, coverage), visible);
    if (baseTap <= 0.0) { continue; }
    let color = textureLoad(source, at, 0);
    let luma = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
    let bokeh = 1.0 + 0.28 * min(luma, 3.0) * smoothstep(2.0, 8.0, abs(neighbor));
    let tap = baseTap * bokeh;
    sum += tap * color;
    weight += tap;
  }
  return sum / weight;
}
`
