var c=128,e=[47,10.3],s=`vec2f(${e[0]}, ${e[1]})`;function i(a,l){let t=n=>a.createTexture({label:n,size:[128,128,e.length],format:"rgba16float",usage:GPUTextureUsage.STORAGE_BINDING|GPUTextureUsage.TEXTURE_BINDING}),o=t("ocean displacement and foam"),r=t("ocean normal and slope variance");return{gpu:{layout:l,displacement:o.createView({dimension:"2d-array"}),differential:r.createView({dimension:"2d-array"}),sampler:a.createSampler({addressModeU:"repeat",addressModeV:"repeat",minFilter:"linear",magFilter:"linear"})},dispose(){o.destroy(),r.destroy()}}}var p=`
@group(3) @binding(4) var oceanDisplacement: texture_2d_array<f32>;
@group(3) @binding(5) var oceanDifferential: texture_2d_array<f32>;
@group(3) @binding(6) var oceanSampler: sampler;

const oceanSpans = ${s};

fn swellAt(p: vec2f) -> vec4f {
  return textureSampleLevel(oceanDisplacement, oceanSampler, p / oceanSpans.x, 0, 0.0);
}

fn chopAt(p: vec2f) -> vec4f {
  return textureSampleLevel(oceanDisplacement, oceanSampler, p / oceanSpans.y, 1, 0.0);
}

fn spectralDisplace(world: vec3f) -> vec3f {
  let shore = oceanShoal(world, frame.camera.w);
  let distance = max(abs(world.x), abs(world.z));
  let swell = swellAt(world.xz).xyz * (1.0 - smoothstep(37.0, 82.0, distance));
  return world + swell * shore.x + vec3f(0.0, shore.z, 0.0);
}

struct SeaSurface { normal: vec3f, foam: f32, variance: f32 }

fn capillarySlope(domain: vec2f, time: f32, width: f32) -> vec2f {
  let along = vec2f(0.91, 0.4146);
  let across = vec2f(-0.58, 0.8146);
  let oblique = vec2f(0.62, -0.7846);
  let first = vec3f(dot(domain, along), dot(domain, across), dot(domain, oblique));
  let waveNumber = vec3f(33.0, 46.0, 61.0);
  let frequency = sqrt(9.81 * waveNumber + 0.000073 * waveNumber * waveNumber * waveNumber);
  let phase = first * waveNumber - time * frequency;
  let fade = 1.0 - smoothstep(vec3f(0.45), vec3f(2.9), width * waveNumber);
  let slope = cos(phase) * fade * vec3f(0.028, 0.016, 0.010);
  return along * slope.x + across * slope.y + oblique * slope.z;
}

fn seaSurface(domain: vec2f, height: f32) -> SeaSurface {
  let sampleWidth = length(fwidth(domain));
  let p = vec3f(domain.x, height, domain.y);
  let time = frame.camera.w;
  let shore = oceanShoal(p, time);
  let swell = textureSampleLevel(oceanDifferential, oceanSampler, domain / oceanSpans.x, 0, 0.0);
  let ripples = textureSampleLevel(oceanDifferential, oceanSampler, domain / oceanSpans.y, 1, 0.0);
  let detail = shore.y * (1.0 - smoothstep(0.24, 1.05, sampleWidth));
  let shoalSlope = (shore.zz - vec2f(oceanShoal(p + vec3f(0.085, 0.0, 0.0), time).z,
    oceanShoal(p + vec3f(0.0, 0.0, 0.085), time).z)) / 0.085;
  let slope = swell.xy * shore.x + ripples.xy * detail + shoalSlope
    + capillarySlope(domain, time, sampleWidth) * shore.y;
  let foam = swellAt(domain).w * shore.x + chopAt(domain).w * detail;
  let variance = ripples.w * (1.0 - detail) * 0.13 + length(fwidth(slope)) * 0.15;
  return SeaSurface(normalize(vec3f(slope.x, 1.0, slope.y)), foam, variance);
}
`;export{i as createOceanSurface,s as lengths,c as resolution,e as spans,p as spectralSurface};
