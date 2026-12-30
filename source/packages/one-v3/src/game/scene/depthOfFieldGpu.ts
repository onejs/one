// precomputed unit vogel spiral taps (cos/sin * sqrt((i + 0.5) / 24)) replace 48 trig + 24 sqrt per pixel.
const vogelTaps = Array.from({ length: 24 }, (_, i) => {
  const angle = i * 2.39996323
  const r = Math.sqrt((i + 0.5) / 24)
  return `vec3f(${(Math.cos(angle) * r).toFixed(7)}, ${(Math.sin(angle) * r).toFixed(7)}, ${r.toFixed(7)})`
}).join(', ')

export const depthOfFieldWGSL = /* wgsl */ `
const dofVogel = array<vec3f, 24>(${vogelTaps});

struct DofBasis {
  zStep: vec2f,
  zBias: f32,
  zw: f32,
  zz: f32,
  cocScale: f32,
  cocFocus: f32,
  limit: f32,
  ortho: bool,
}

fn dofIgn(pixel: vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(pixel, vec2f(0.06711056, 0.00583715))));
}

fn makeDofBasis(origin: vec2f, size: vec2f, limit: f32) -> DofBasis {
  let z = vec4f(frame.eye.w, frame.right.w, frame.up.w, frame.forward.w);
  let invSize = vec2f(2.0, -2.0) / size;
  let rayScale = invSize / frame.timeWeight.xy;
  let ndcBias = (vec2f(0.5) - origin) * invSize + vec2f(-1.0, 1.0);
  let rayBias = (ndcBias + frame.timeWeight.zw) / frame.timeWeight.xy;
  let focus = frame.params.x;
  let aperture = frame.params.y;
  let magnification = frame.timeWeight.y * 0.5 * size.y;
  let cocFocus = aperture * magnification;
  return DofBasis(
    z.xy * rayScale,
    z.z - dot(z.xy, rayBias),
    z.w,
    z.z,
    cocFocus / focus,
    cocFocus,
    limit,
    frame.params.z > 0.0,
  );
}

fn focusRadius(pixel: vec2i, b: DofBasis) -> f32 {
  let sampleDepth = textureLoad(depth, pixel, 0);
  let distance = select(
    b.zw / min(-0.000001, sampleDepth + b.zBias - dot(b.zStep, vec2f(pixel))),
    (b.zw - sampleDepth) / b.zz,
    b.ortho,
  );
  let radius = b.cocScale - b.cocFocus / max(distance, 0.001);
  return clamp(radius, -b.limit, b.limit);
}

@fragment fn depthOfField(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = vec2i(position.xy);
  let center = textureLoad(source, pixel, 0);
  let origin = frame.region.xy;
  let size = frame.region.zw;
  if (any(position.xy < origin) || any(position.xy >= origin + size)) { return center; }

  let limit = min(32.0, 0.06 * min(size.x, size.y));
  let basis = makeDofBasis(origin, size, limit);
  let circle = focusRadius(pixel, basis);
  let search = max(2.0, mix(abs(circle), limit, 0.25));
  let spin = dofIgn(floor(position.xy)) * 6.2831853;
  let rotC = cos(spin) * search;
  let rotS = sin(spin) * search;
  let maxCoord = origin + size - 1.0;
  var sum = center;
  var weight = 1.0;
  for (var i = 0u; i < 24u; i += 4u) {
    let td0 = dofVogel[i];
    let td1 = dofVogel[i + 1u];
    let td2 = dofVogel[i + 2u];
    let td3 = dofVogel[i + 3u];
    let at0 = vec2i(clamp(position.xy + vec2f(td0.x * rotC - td0.y * rotS, td0.x * rotS + td0.y * rotC), origin, maxCoord));
    let at1 = vec2i(clamp(position.xy + vec2f(td1.x * rotC - td1.y * rotS, td1.x * rotS + td1.y * rotC), origin, maxCoord));
    let at2 = vec2i(clamp(position.xy + vec2f(td2.x * rotC - td2.y * rotS, td2.x * rotS + td2.y * rotC), origin, maxCoord));
    let at3 = vec2i(clamp(position.xy + vec2f(td3.x * rotC - td3.y * rotS, td3.x * rotS + td3.y * rotC), origin, maxCoord));
    let nb0 = focusRadius(at0, basis);
    let nb1 = focusRadius(at1, basis);
    let nb2 = focusRadius(at2, basis);
    let nb3 = focusRadius(at3, basis);
    {
      let coverage = select(max(0.0, circle), -nb0, nb0 < 0.0);
      let visible = circle >= 0.0 || nb0 <= circle + 0.5;
      let radius = td0.z * search;
      let baseTap = select(0.0, smoothstep(radius - 1.0, radius + 1.0, coverage), visible);
      if (baseTap > 0.0) {
        let color = textureLoad(source, at0, 0);
        let luma = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
        let tap = baseTap * (1.0 + 0.28 * min(luma, 3.0) * smoothstep(2.0, 8.0, abs(nb0)));
        sum += tap * color;
        weight += tap;
      }
    }
    {
      let coverage = select(max(0.0, circle), -nb1, nb1 < 0.0);
      let visible = circle >= 0.0 || nb1 <= circle + 0.5;
      let radius = td1.z * search;
      let baseTap = select(0.0, smoothstep(radius - 1.0, radius + 1.0, coverage), visible);
      if (baseTap > 0.0) {
        let color = textureLoad(source, at1, 0);
        let luma = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
        let tap = baseTap * (1.0 + 0.28 * min(luma, 3.0) * smoothstep(2.0, 8.0, abs(nb1)));
        sum += tap * color;
        weight += tap;
      }
    }
    {
      let coverage = select(max(0.0, circle), -nb2, nb2 < 0.0);
      let visible = circle >= 0.0 || nb2 <= circle + 0.5;
      let radius = td2.z * search;
      let baseTap = select(0.0, smoothstep(radius - 1.0, radius + 1.0, coverage), visible);
      if (baseTap > 0.0) {
        let color = textureLoad(source, at2, 0);
        let luma = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
        let tap = baseTap * (1.0 + 0.28 * min(luma, 3.0) * smoothstep(2.0, 8.0, abs(nb2)));
        sum += tap * color;
        weight += tap;
      }
    }
    {
      let coverage = select(max(0.0, circle), -nb3, nb3 < 0.0);
      let visible = circle >= 0.0 || nb3 <= circle + 0.5;
      let radius = td3.z * search;
      let baseTap = select(0.0, smoothstep(radius - 1.0, radius + 1.0, coverage), visible);
      if (baseTap > 0.0) {
        let color = textureLoad(source, at3, 0);
        let luma = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
        let tap = baseTap * (1.0 + 0.28 * min(luma, 3.0) * smoothstep(2.0, 8.0, abs(nb3)));
        sum += tap * color;
        weight += tap;
      }
    }
  }
  return sum / weight;
}
`
