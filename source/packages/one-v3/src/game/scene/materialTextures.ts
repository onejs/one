import tgpu, { type Configurable } from 'typegpu'
import * as d from 'typegpu/data'
import { drawnParticles } from './particleSlots'
import { filterable, type TextureBinding } from './texture'
import type { BufferBinding } from './buffers'
import type { Material } from './components'

type TextureMap = Exclude<MaterialMap, { kind: 'buffer' }>
const writes = (map: TextureMap) => map.slot?.access === 'write'

/** texture bindings for slots a compute kernel reads or writes */
export function textureMaps(textures: readonly TextureBinding[] = [], name: string) {
  if (new Set(textures.map(({ slot }) => slot)).size !== textures.length)
    throw new Error(`${name} repeats a texture slot`)
  return textures.map(({ slot, texture }): MaterialMap => ({
    id: texture,
    kind: slot.kind,
    srgb: false,
    slot,
  }))
}
const standardMaps = [
  'colorTexture',
  'ormTexture',
  'normalTexture',
  'emissiveTexture',
  'occlusion',
  'detailNormalTexture',
] as const

export type MaterialMap =
  | {
      id: number
      kind: TextureBinding['slot']['kind']
      srgb: boolean
      normal?: boolean
      slot?: TextureBinding['slot']
    }
  | { id: number; kind: 'buffer'; data: BufferBinding['slot'] }

export function bufferMaps(buffers: readonly BufferBinding[] = [], name: string) {
  if (new Set(buffers.map(({ slot }) => slot)).size !== buffers.length)
    throw new Error(`${name} repeats a buffer slot`)
  return buffers.map(({ slot, buffer }): MaterialMap => ({
    id: buffer,
    kind: 'buffer',
    data: slot,
  }))
}

export function materialTextures(mat: Partial<Material>) {
  const maps: MaterialMap[] = []
  const samples = standardMaps.map((key, i) => {
    const id = key === 'occlusion' ? mat.gltf?.occlusion : mat[key]
    if (!id) return undefined
    const index = maps.length
    maps.push({ id, kind: '2d', srgb: i === 0 || i === 3, normal: i === 2 || i === 5 })
    const uv =
      i === 5
        ? '(in.uv * matUniform.mapParams.w)'
        : mat.gltf?.uvSets[i] === 1
          ? 'in.uv1'
          : 'in.uv'
    return `textureSampleBias(map${index}, sample${index}, ${uv}, frame.renderParams.x)`
  })
  for (const { slot, texture } of mat.textures ?? []) {
    if (maps.some((map) => map.kind !== 'buffer' && map.slot === slot))
      throw new Error('Scene.material repeats a texture slot')
    maps.push({ id: texture, kind: slot.kind, srgb: false, slot })
  }
  maps.push(...bufferMaps(mat.buffers, 'Scene.material'))
  // last, so the shader finds an emitter's particles at the end of its maps
  if (mat.particles)
    maps.push({ id: mat.particles.buffer, kind: 'buffer', data: drawnParticles })
  if (!maps.length) return undefined
  readOnly(maps, 'Scene.material')

  const [base, orm, normal, emission, occlusion, detailNormal] = samples
  const normalUv = mat.gltf?.uvSets[2] === 1 ? 'in.uv1' : 'in.uv'
  const mappedBase = normal ? `mapNormal(n, in.world, ${normalUv}, ${normal}.xyz)` : 'n'
  const normalExpr = detailNormal
    ? `mapDetailNormal(${mappedBase}, in.world, in.uv, ${detailNormal}.xyz)`
    : mappedBase
  return {
    maps,
    ...textureShader(maps, 2),
    color: base ? `in.color * ${base}` : 'in.color',
    alpha: base ? `in.alpha * ${base}.a` : 'in.alpha',
    normal: normalExpr,
    normalFunction: `${
      normal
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
        : ''
    }${
      detailNormal
        ? /* wgsl */ `
fn mapDetailNormal(n: vec3f, p: vec3f, uv: vec2f, texel: vec3f) -> vec3f {
  let scaledUv = uv * matUniform.mapParams.w;
  let foot = max(length(dpdx(scaledUv)), length(dpdy(scaledUv)));
  let px = dpdx(p);
  let py = dpdy(p);
  let tx = dpdx(uv);
  let ty = dpdy(uv);
  let strength = matUniform.response.w * clamp(1.0 - smoothstep(0.25, 1.1, foot), 0.0, 1.0);
  if (strength <= 0.001) { return n; }
  let det = tx.x * ty.y - tx.y * ty.x;
  let tangent = (px * ty.y - py * tx.y) * sign(det);
  let ortho = tangent - n * dot(tangent, n);
  let lengthSq = dot(ortho, ortho);
  let t = ortho * inverseSqrt(max(lengthSq, 1e-20));
  let b = cross(n, t) * sign(det * dot(cross(px, py), n));
  let bump = texel * 2.0 - 1.0;
  let mapped = (t * bump.x + b * bump.y) * strength + n * max(bump.z, 0.01);
  return select(n, normalize(mapped), lengthSq > 1e-20);
}`
        : ''
    }`,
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
  let next = start
  const bindings = maps.map((map) => {
    const binding = next
    next += map.kind === 'buffer' || writes(map) ? 1 : 2
    return binding
  })
  return {
    bindings,
    declarations: maps
      .map((map, i) =>
        map.kind === 'buffer'
          ? `
@group(1) @binding(${bindings[i]}) var<storage, ${map.data.access === 'write' ? 'read_write' : 'read'}> data${i}: array<Element${i}>;`
          : writes(map)
            ? `
@group(1) @binding(${bindings[i]}) var map${i}: texture_storage_${map.kind}<${map.slot?.format}, write>;`
            : `
@group(1) @binding(${bindings[i]}) var map${i}: texture_${map.kind}<${map.slot?.format === 'r32uint' ? 'u32' : 'f32'}>;
@group(1) @binding(${bindings[i] + 1}) var sample${i}: sampler;`,
      )
      .join(''),
    externals: Object.fromEntries(
      maps.flatMap((map, i) =>
        map.kind === 'buffer' ? [[`Element${i}`, map.data.schema]] : [],
      ),
    ),
    config(cfg: Configurable) {
      const { rawCodeSnippet } = tgpu['~unstable']
      for (const [i, map] of maps.entries()) {
        if (map.kind === 'buffer') {
          cfg = cfg.with<unknown>(
            map.data.data,
            rawCodeSnippet(
              `data${i}`,
              d.arrayOf(map.data.schema, 0),
              map.data.access === 'write' ? 'mutable' : 'readonly',
            ),
          )
          continue
        }
        const { kind, slot } = map
        if (!slot) continue
        if (slot.access === 'write' && slot.format && kind !== 'cube') {
          cfg = cfg.with<unknown>(
            slot.texture,
            rawCodeSnippet(
              `map${i}`,
              kind === '3d'
                ? d.textureStorage3d(slot.format)
                : d.textureStorage2d(slot.format),
              'handle',
              false,
            ),
          )
          continue
        }
        const sample = slot.format === 'r32uint' ? d.u32 : d.f32
        cfg = cfg
          .with<unknown>(
            slot.texture,
            rawCodeSnippet(
              `map${i}`,
              kind === 'cube'
                ? d.textureCube(sample)
                : kind === '3d'
                  ? d.texture3d(sample)
                  : d.texture2d(sample),
              'handle',
              false,
            ),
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

export function mapLayoutEntries(
  maps: readonly MaterialMap[],
  bindings: readonly number[],
  visibility: (map: MaterialMap) => number,
) {
  return maps.flatMap((map, i): GPUBindGroupLayoutEntry[] =>
    map.kind === 'buffer'
      ? [
          {
            binding: bindings[i],
            visibility: visibility(map),
            buffer: {
              type: map.data.access === 'write' ? 'storage' : 'read-only-storage',
            },
          },
        ]
      : writes(map)
        ? [
            {
              binding: bindings[i],
              visibility: visibility(map),
              storageTexture: {
                format: map.slot!.format!,
                viewDimension: map.kind === '3d' ? '3d' : '2d',
              },
            },
          ]
        : [
            {
              binding: bindings[i],
              visibility: visibility(map),
              texture: {
                viewDimension: map.kind,
                sampleType:
                  map.slot?.format === 'r32uint'
                    ? 'uint'
                    : filterable(map.slot?.format)
                      ? 'float'
                      : 'unfilterable-float',
              },
            },
            {
              binding: bindings[i] + 1,
              visibility: visibility(map),
              sampler: { type: 'filtering' },
            },
          ],
  )
}

/** materials and effects draw; only a compute kernel writes */
export function readOnly(maps: readonly MaterialMap[], name: string) {
  if (
    maps.some(
      (map) => (map.kind === 'buffer' ? map.data.access : map.slot?.access) === 'write',
    )
  )
    throw new Error(
      `${name} reads its buffers and textures; write them from Scene.compute`,
    )
  return maps
}

export const materialLayoutEntries = (maps: readonly MaterialMap[]) =>
  mapLayoutEntries(
    maps,
    textureShader(maps, 2).bindings,
    (map) =>
      GPUShaderStage.FRAGMENT |
      (map.kind === 'buffer' || map.slot ? GPUShaderStage.VERTEX : 0),
  )
