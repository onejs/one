import tgpu, { type Configurable } from 'typegpu'
import * as d from 'typegpu/data'
import type { Material } from './components'
import type { TextureBinding } from './texture'

const textureTypes = { '2d': d.texture2d, cube: d.textureCube, '3d': d.texture3d }
const standardMaps = [
  'colorTexture',
  'ormTexture',
  'normalTexture',
  'emissiveTexture',
  'occlusion',
] as const

export type MaterialMap = {
  id: number
  kind: TextureBinding['slot']['kind']
  srgb: boolean
  normal?: boolean
  slot?: TextureBinding['slot']
}

export function materialTextures(mat: Partial<Material>) {
  const maps: MaterialMap[] = []
  const samples = standardMaps.map((key, i) => {
    const id = key === 'occlusion' ? mat.gltf?.occlusion : mat[key]
    if (!id) return undefined
    const index = maps.length
    maps.push({ id, kind: '2d', srgb: i === 0 || i === 3, normal: i === 2 })
    const uv = mat.gltf?.uvSets[i] === 1 ? 'in.uv1' : 'in.uv'
    return `textureSample(map${index}, sample${index}, ${uv})`
  })
  for (const { slot, texture } of mat.textures ?? []) {
    if (maps.some((map) => map.slot === slot))
      throw new Error('Scene.material repeats a texture slot')
    maps.push({ id: texture, kind: slot.kind, srgb: false, slot })
  }
  if (!maps.length) return undefined

  const [base, orm, normal, emission, occlusion] = samples
  return {
    maps,
    ...textureShader(maps, 2),
    color: base ? `in.color * ${base}` : 'in.color',
    alpha: base ? `in.alpha * ${base}.a` : 'in.alpha',
    normal: normal
      ? `mapNormal(n, in.world, ${mat.gltf?.uvSets[2] === 1 ? 'in.uv1' : 'in.uv'}, ${normal}.xyz)`
      : 'n',
    normalFunction: normal
      ? /* wgsl */ `
fn mapNormal(n: vec3f, p: vec3f, uv: vec2f, texel: vec3f) -> vec3f {
  let px = dpdx(p);
  let py = dpdy(p);
  let tx = dpdx(uv);
  let ty = dpdy(uv);
  let det = tx.x * ty.y - tx.y * ty.x;
  let tangent = (px * ty.y - py * tx.y) * sign(det);
  let ortho = tangent - n * dot(tangent, n);
  let lengthSq = dot(ortho, ortho);
  let t = ortho * inverseSqrt(max(lengthSq, 1e-20));
  let b = cross(n, t) * sign(det * dot(cross(px, py), n));
  let bump = texel * 2.0 - 1.0;
  let mapped = (t * bump.x + b * bump.y) * matUniform.mapParams.x + n * bump.z;
  return select(n, normalize(mapped), lengthSq > 1e-20);
}`
      : '',
    orm: orm ? `let orm = ${orm}.rgb;` : 'let orm = vec3f(1.0);',
    emission: emission
      ? `matUniform.emissive.rgb * ${emission}.rgb`
      : 'matUniform.emissive.rgb',
    occlusion: occlusion
      ? `mix(1.0, ${occlusion}.r, matUniform.mapParams.y)`
      : mat.gltf
        ? '1.0'
        : 'orm.r',
  }
}

export function textureShader(maps: readonly MaterialMap[], start: number) {
  return {
    declarations: maps
      .map(
        ({ kind }, i) => `
@group(1) @binding(${start + i * 2}) var map${i}: texture_${kind}<f32>;
@group(1) @binding(${start + i * 2 + 1}) var sample${i}: sampler;`,
      )
      .join(''),
    config(cfg: Configurable) {
      const { rawCodeSnippet } = tgpu['~unstable']
      for (const [i, { kind, slot }] of maps.entries()) {
        if (!slot) continue
        cfg = cfg
          .with<unknown>(
            slot.texture,
            rawCodeSnippet(`map${i}`, textureTypes[kind](), 'handle', false),
          )
          .with<unknown>(
            slot.sampler,
            rawCodeSnippet(`sample${i}`, d.sampler(), 'handle', false),
          )
      }
      return cfg
    },
  }
}
