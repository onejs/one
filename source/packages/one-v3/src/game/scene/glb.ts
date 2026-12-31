import { hold, release } from '../assets'
import {
  aim,
  cross3,
  dot3,
  normalize3,
  quatFromBasis,
  type Vec3Tuple,
  type Vec4Tuple,
} from '../math'
import { registerMaterial, meshStore, type Geometry } from './components'
import { texture } from './texture'
import type { ModelViewerPart } from './ModelViewer'

// glTF 2.0 binary: a 12 byte header, then a JSON chunk and a BIN chunk
const magic = 0x46546c67
const jsonChunk = 0x4e4f534a
const binChunk = 0x004e4942

// glTF aligns every accessor to its component size, so its data reads through
// typed views of the little-endian BIN chunk
const components: Record<
  number,
  {
    array:
      | Int8ArrayConstructor
      | Uint8ArrayConstructor
      | Int16ArrayConstructor
      | Uint16ArrayConstructor
      | Uint32ArrayConstructor
      | Float32ArrayConstructor
    max?: number
  }
> = {
  5120: { array: Int8Array, max: 127 },
  5121: { array: Uint8Array, max: 255 },
  5122: { array: Int16Array, max: 32767 },
  5123: { array: Uint16Array, max: 65535 },
  5125: { array: Uint32Array },
  5126: { array: Float32Array },
}
const widths: Record<string, number> = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4, MAT4: 16 }

type Accessor = {
  bufferView?: number
  byteOffset?: number
  componentType: number
  normalized?: boolean
  count: number
  type: string
  sparse?: {
    count: number
    indices: { bufferView: number; byteOffset?: number; componentType: number }
    values: { bufferView: number; byteOffset?: number }
  }
}
type Primitive = {
  attributes: Record<string, number>
  indices?: number
  material?: number
  mode?: number
}
type Node = {
  name?: string
  extras?: unknown
  children?: number[]
  mesh?: number
  skin?: number
  matrix?: number[]
  translation?: Vec3Tuple
  rotation?: Vec4Tuple
  scale?: Vec3Tuple
}
type TextureInfo = { index: number; texCoord?: number }
type Sampler = { wrapS?: number; wrapT?: number; minFilter?: number; magFilter?: number }
type GltfMaterial = {
  name?: string
  doubleSided?: boolean
  alphaMode?: 'OPAQUE' | 'MASK' | 'BLEND'
  alphaCutoff?: number
  normalTexture?: TextureInfo & { scale?: number }
  occlusionTexture?: TextureInfo & { strength?: number }
  emissiveTexture?: TextureInfo
  emissiveFactor?: [number, number, number]
  pbrMetallicRoughness?: {
    baseColorFactor?: [number, number, number, number]
    baseColorTexture?: TextureInfo
    metallicRoughnessTexture?: TextureInfo
    roughnessFactor?: number
    metallicFactor?: number
  }
  extensions?: {
    KHR_materials_transmission?: { transmissionFactor?: number }
    KHR_materials_ior?: { ior?: number }
    KHR_materials_volume?: {
      thicknessFactor?: number
      attenuationColor?: [number, number, number]
      attenuationDistance?: number
    }
    KHR_materials_clearcoat?: {
      clearcoatFactor?: number
      clearcoatRoughnessFactor?: number
    }
    KHR_materials_specular?: { specularFactor?: number }
  }
}
type Gltf = {
  scene?: number
  scenes?: { nodes: number[] }[]
  nodes: Node[]
  meshes: { primitives: Primitive[] }[]
  skins?: { joints: number[]; inverseBindMatrices?: number }[]
  animations?: {
    name?: string
    channels: {
      sampler: number
      target: { node?: number; path: 'translation' | 'rotation' | 'scale' | 'weights' }
    }[]
    samplers: {
      input: number
      output: number
      interpolation?: 'LINEAR' | 'STEP' | 'CUBICSPLINE'
    }[]
  }[]
  accessors: Accessor[]
  bufferViews: { byteOffset?: number; byteLength: number; byteStride?: number }[]
  materials?: GltfMaterial[]
  textures?: {
    source?: number
    sampler?: number
    extensions?: { KHR_texture_basisu?: { source: number } }
  }[]
  images?: { bufferView?: number; uri?: string }[]
  samplers?: Sampler[]
  extensionsRequired?: string[]
}

export type GlbNode = {
  readonly name: string | null
  readonly extras: unknown
}

export type GlbPart = ModelViewerPart & {
  readonly nodes: readonly GlbNode[]
  readonly materialName?: string
}

export type GlbOptions = {
  nodes: true
  attribute?: string
  pool?: number
}

function wrapMode(mode?: number): GPUAddressMode {
  return mode === 33071 ? 'clamp-to-edge' : mode === 33648 ? 'mirror-repeat' : 'repeat'
}

/** @internal a node's column-major local matrix */
export function local(node: Node): number[] {
  if (node.matrix) return node.matrix
  const [x, y, z, w] = node.rotation ?? [0, 0, 0, 1]
  const [sx, sy, sz] = node.scale ?? [1, 1, 1]
  const [tx, ty, tz] = node.translation ?? [0, 0, 0]
  return [
    (1 - 2 * (y * y + z * z)) * sx,
    2 * (x * y + z * w) * sx,
    2 * (x * z - y * w) * sx,
    0,
    2 * (x * y - z * w) * sy,
    (1 - 2 * (x * x + z * z)) * sy,
    2 * (y * z + x * w) * sy,
    0,
    2 * (x * z + y * w) * sz,
    2 * (y * z - x * w) * sz,
    (1 - 2 * (x * x + y * y)) * sz,
    0,
    tx,
    ty,
    tz,
    1,
  ]
}

/** @internal decomposes a glTF node matrix or preserves its authored TRS */
export function nodeTransform(node: Node): {
  position: Vec3Tuple
  rotation: Vec4Tuple
  scale: Vec3Tuple
} {
  const m = node.matrix
  if (!m)
    return {
      position: node.translation ?? [0, 0, 0],
      rotation: node.rotation ?? [0, 0, 0, 1],
      scale: node.scale ?? [1, 1, 1],
    }
  const x: Vec3Tuple = [m[0], m[1], m[2]]
  const y: Vec3Tuple = [m[4], m[5], m[6]]
  const z: Vec3Tuple = [m[8], m[9], m[10]]
  const sx = Math.hypot(...x) * (dot3(x, cross3(y, z)) < 0 ? -1 : 1)
  const sy = Math.hypot(...y),
    sz = Math.hypot(...z)
  const unit = (v: Vec3Tuple, length: number): Vec3Tuple => [
    v[0] / length,
    v[1] / length,
    v[2] / length,
  ]
  const r = sx ? unit(x, sx) : undefined
  const u = sy ? unit(y, sy) : undefined
  const f = sz ? unit(z, sz) : undefined
  let rotation: Vec4Tuple = [0, 0, 0, 1]
  if (r && u) rotation = quatFromBasis(r, u, f ?? cross3(r, u))
  else if (r && f) rotation = quatFromBasis(r, cross3(f, r), f)
  else if (u && f) rotation = quatFromBasis(cross3(u, f), u, f)
  else if (r) {
    const up = normalize3(cross3(Math.abs(r[1]) < 0.9 ? [0, 1, 0] : [0, 0, 1], r))
    rotation = quatFromBasis(r, up, cross3(r, up))
  } else if (u) {
    const forward = normalize3(cross3(Math.abs(u[0]) < 0.9 ? [1, 0, 0] : [0, 0, 1], u))
    rotation = quatFromBasis(cross3(u, forward), u, forward)
  } else if (f) rotation = aim(f)
  return { position: [m[12], m[13], m[14]], rotation, scale: [sx, sy, sz] }
}

function multiply(a: number[], b: number[]): number[] {
  const out = Array<number>(16).fill(0)
  for (let column = 0; column < 4; column++)
    for (let row = 0; row < 4; row++)
      for (let k = 0; k < 4; k++)
        out[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k]
  return out
}

function sameBasis(a: number[], b: number[]) {
  if (a === b) return true
  for (let i = 0; i < 12; i++) if (a[i] !== b[i]) return false
  return true
}

/** reads a glTF binary (.glb) into parts; pass `{ nodes: true, attribute }` to retain node ancestry and custom vertex attributes */
export function glb(data: ArrayBuffer): ModelViewerPart[]
export function glb(data: ArrayBuffer, options: GlbOptions): GlbPart[]
export function glb(
  data: ArrayBuffer,
  options?: GlbOptions,
): ModelViewerPart[] | GlbPart[] {
  const { gltf, part, roots, held } = open(data, options)
  const parts: GlbPart[] = []
  const visit = (index: number, parent: number[], ancestry: GlbNode[]) => {
    const node = gltf.nodes[index]
    const transform = local(node)
    const world = parent === identity ? transform : multiply(parent, transform)
    const nextAncestry: GlbNode[] = [
      ...ancestry,
      { name: node.name ?? null, extras: node.extras },
    ]
    if (node.mesh !== undefined)
      for (const primitive of gltf.meshes[node.mesh].primitives)
        parts.push(part(primitive, world, nextAncestry))
    for (const child of node.children ?? []) visit(child, world, nextAncestry)
  }
  try {
    for (const root of roots) visit(root, identity, [])
    return parts
  } catch (error) {
    held.forEach(release)
    throw error
  }
}

const identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]

const supportedExtensions = new Set([
  'KHR_texture_basisu',
  'KHR_mesh_quantization',
  'KHR_materials_transmission',
  'KHR_materials_ior',
  'KHR_materials_volume',
  'KHR_materials_clearcoat',
  'KHR_materials_specular',
])

/** @internal parses a glTF binary; `part` builds one primitive's mesh in the space of matrix `m` */
export function open(data: ArrayBuffer, options?: { attribute?: string; pool?: number }) {
  const view = new DataView(data)
  if (view.getUint32(0, true) !== magic) throw new Error('not a glTF binary')
  let gltf: Gltf | undefined
  let bin: DataView | undefined
  for (let at = 12; at < data.byteLength;) {
    const length = view.getUint32(at, true)
    const type = view.getUint32(at + 4, true)
    if (type === jsonChunk)
      gltf = JSON.parse(new TextDecoder().decode(new Uint8Array(data, at + 8, length)))
    if (type === binChunk) bin = new DataView(data, at + 8, length)
    at += 8 + length
  }
  if (!gltf) throw new Error('glTF binary has no JSON chunk')
  const unsupported = gltf.extensionsRequired?.filter(
    (name) => !supportedExtensions.has(name),
  )
  if (unsupported?.length)
    throw new Error(`glTF extensions are not supported: ${unsupported.join(', ')}`)
  const { accessors, bufferViews } = gltf
  const asset = options?.pool === undefined ? undefined : { pool: options.pool }
  const held: number[] = []
  const textures = new Map<number, number>()
  const materials = new Map<number | undefined, { id: number; uvSets: number[] }>()
  const textureOf = (info?: TextureInfo): number | undefined => {
    if (!info) return undefined
    const cached = textures.get(info.index)
    if (cached !== undefined) return cached
    const entry = gltf.textures?.[info.index]
    const source = entry?.extensions?.KHR_texture_basisu?.source ?? entry?.source
    const image = source === undefined ? undefined : gltf.images?.[source]
    if (!image) throw new Error('glTF texture has no image')
    let bytes: Uint8Array<ArrayBuffer> | string
    if (image.bufferView !== undefined) {
      if (!bin) throw new Error('glTF binary has no BIN chunk')
      const view = bufferViews[image.bufferView]
      const offset = view.byteOffset ?? 0
      if (offset < 0 || offset + view.byteLength > bin.byteLength)
        throw new Error('invalid glTF image range')
      bytes = new Uint8Array(data, bin.byteOffset + offset, view.byteLength).slice()
    } else if (image.uri !== undefined) {
      bytes = image.uri
    } else {
      throw new Error('glTF image has no source')
    }
    const sampler =
      entry?.sampler === undefined ? undefined : gltf.samplers?.[entry.sampler]
    const min = sampler?.minFilter
    const id = texture(bytes, {
      ...asset,
      mipmaps: min !== 9728 && min !== 9729,
      sampler: {
        addressModeU: wrapMode(sampler?.wrapS),
        addressModeV: wrapMode(sampler?.wrapT),
        magFilter: sampler?.magFilter === 9728 ? 'nearest' : 'linear',
        minFilter: min === 9728 || min === 9984 || min === 9986 ? 'nearest' : 'linear',
        mipmapFilter: min === 9984 || min === 9985 ? 'nearest' : 'linear',
      },
    })
    textures.set(info.index, id)
    return id
  }

  const materialOf = (index: number | undefined, source?: GltfMaterial) => {
    const cached = materials.get(index)
    if (cached) return cached
    const pbr = source?.pbrMetallicRoughness
    const ext = source?.extensions
    const [base, orm, normal, emissive, occlusion] = [
      pbr?.baseColorTexture,
      pbr?.metallicRoughnessTexture,
      source?.normalTexture,
      source?.emissiveTexture,
      source?.occlusionTexture,
    ]
    const uvSets = [base, orm, normal, emissive, occlusion].map((info) =>
      info ? (info.texCoord ?? 0) : -1,
    )
    if (uvSets.some((set) => set > 1))
      throw new Error('glTF textures require TEXCOORD_0 or TEXCOORD_1')
    const id = registerMaterial(
      {
        color: pbr?.baseColorFactor,
        roughness: pbr?.roughnessFactor ?? 1,
        metalness: pbr?.metallicFactor ?? 1,
        colorTexture: textureOf(base),
        ormTexture: textureOf(orm),
        normalTexture: textureOf(normal),
        normalScale: source?.normalTexture?.scale,
        emissiveTexture: textureOf(emissive),
        emissive: source?.emissiveFactor,
        alpha:
          source?.alphaMode === 'MASK'
            ? 'mask'
            : source?.alphaMode === 'BLEND'
              ? 'blend'
              : 'opaque',
        alphaCutoff: source?.alphaCutoff,
        transmission: ext?.KHR_materials_transmission?.transmissionFactor,
        ior: ext?.KHR_materials_ior?.ior,
        thickness: ext?.KHR_materials_volume?.thicknessFactor,
        attenuationColor: ext?.KHR_materials_volume?.attenuationColor,
        attenuationDistance: ext?.KHR_materials_volume?.attenuationDistance,
        clearcoat: ext?.KHR_materials_clearcoat?.clearcoatFactor,
        clearcoatRoughness: ext?.KHR_materials_clearcoat?.clearcoatRoughnessFactor,
        specular: ext?.KHR_materials_specular?.specularFactor,
        doubleSided: source?.doubleSided,
      },
      asset,
      {
        occlusion: textureOf(occlusion) ?? 0,
        strength: source?.occlusionTexture?.strength ?? 1,
        uvSets,
      },
    )
    held.push(id)
    const result = { id, uvSets }
    materials.set(index, result)
    return result
  }

  const decode = <T extends Float32Array | Uint32Array>(
    index: number,
    Output: new (length: number) => T,
    vertices?: T,
    offset = 0,
  ) => {
    const accessor = accessors[index]
    const component = components[accessor?.componentType]
    const width = widths[accessor?.type]
    if (!component || !width) throw new Error('unsupported glTF accessor')
    if (vertices && (width !== 3 || accessor.count * 9 !== vertices.length))
      throw new Error('glTF vertex attribute does not match positions')
    const out = vertices ?? new Output(accessor.count * width)
    const pitch = vertices ? 9 : width
    const scale = accessor.normalized && component.max ? 1 / component.max : 1
    const elements = (
      type: (typeof components)[number],
      byteOffset: number,
      length: number,
    ) => {
      if (!bin) throw new Error('glTF binary has no BIN chunk')
      return new type.array(data, bin.byteOffset + byteOffset, length)
    }
    const readAt = (src: ArrayLike<number>, at: number, row: number, n = width) => {
      const start = row * pitch + offset
      for (let c = 0; c < n; c++) {
        const raw = src[at + c]
        out[start + c] = scale === 1 ? raw : Math.max(-1, raw * scale)
      }
    }
    if (accessor.bufferView !== undefined && accessor.count > 0) {
      const bufferView = bufferViews[accessor.bufferView]
      const size = component.array.BYTES_PER_ELEMENT
      const stride = (bufferView.byteStride ?? size * width) / size
      const source = elements(
        component,
        (bufferView.byteOffset ?? 0) + (accessor.byteOffset ?? 0),
        (accessor.count - 1) * stride + width,
      )
      if (stride !== width || pitch !== width) {
        for (let i = 0; i < accessor.count; i++) readAt(source, i * stride, i)
      } else if (scale === 1) out.set(source)
      else readAt(source, 0, 0, out.length)
    }
    if (accessor.sparse) {
      const { count, indices, values } = accessor.sparse
      const indexType = components[indices.componentType]
      if (![5121, 5123, 5125].includes(indices.componentType) || count > accessor.count)
        throw new Error('invalid glTF sparse accessor')
      const rows = elements(
        indexType,
        (bufferViews[indices.bufferView].byteOffset ?? 0) + (indices.byteOffset ?? 0),
        count,
      )
      const source = elements(
        component,
        (bufferViews[values.bufferView].byteOffset ?? 0) + (values.byteOffset ?? 0),
        count * width,
      )
      let previous = -1
      for (let i = 0; i < count; i++) {
        const row = rows[i]
        if (row <= previous || row >= accessor.count)
          throw new Error('invalid glTF sparse index')
        readAt(source, i * width, row)
        previous = row
      }
    }
    return {
      values: out,
      width,
      componentType: accessor.componentType,
      normalized: !!accessor.normalized,
    }
  }

  const read = (index: number) => decode(index, Float32Array)

  const bake = (primitive: Primitive, m: number[], skin?: Geometry['skin']) => {
    if ((primitive.mode ?? 4) !== 4)
      throw new Error('only triangle glTF primitives are supported')
    // perf: unpack positions, normals and RGB directly into the mesh.
    // staging these attributes took 17 MB of extra buffers for 38 MB of geometry.
    const count = accessors[primitive.attributes.POSITION].count
    const vertices = new Float32Array(count * 9)
    decode(primitive.attributes.POSITION, Float32Array, vertices)
    if (skin && skin.joints.length !== count * 4)
      throw new Error('glTF skin vertex count does not match positions')
    const { NORMAL: normal, COLOR_0: color } = primitive.attributes
    if (normal !== undefined) decode(normal, Float32Array, vertices, 3)
    const rgba =
      color !== undefined && accessors[color].type === 'VEC4'
        ? read(color).values
        : undefined
    if (color !== undefined && !rgba) decode(color, Float32Array, vertices, 6)
    const uvs =
      primitive.attributes.TEXCOORD_0 === undefined
        ? undefined
        : read(primitive.attributes.TEXCOORD_0).values
    let custom: Float32Array | undefined
    if (options?.attribute) {
      const attrIdx = primitive.attributes[options.attribute]
      if (attrIdx === undefined)
        throw new Error(`glTF primitive missing requested attribute ${options.attribute}`)
      const raw = read(attrIdx)
      if (raw.width === 4 && raw.values.length === count * 4) custom = raw.values
      else {
        custom = new Float32Array(count * 4)
        for (let i = 0; i < count; i++) {
          for (let k = 0; k < Math.min(4, raw.width); k++)
            custom[i * 4 + k] = raw.values[i * raw.width + k]
        }
      }
    }
    const indices =
      primitive.indices === undefined
        ? Uint32Array.from({ length: count }, (_, i) => i)
        : decode(primitive.indices, Uint32Array).values
    const source =
      primitive.material === undefined ? undefined : gltf.materials?.[primitive.material]
    const material = materialOf(primitive.material, source)
    const uv1 =
      primitive.attributes.TEXCOORD_1 === undefined
        ? undefined
        : read(primitive.attributes.TEXCOORD_1).values
    if ((material.uvSets.includes(0) && !uvs) || (material.uvSets.includes(1) && !uv1))
      throw new Error(
        'glTF primitive is missing texture coordinates required by its material',
      )
    const alpha = rgba ? new Float32Array(count) : undefined

    const n = [
      m[5] * m[10] - m[6] * m[9],
      m[6] * m[8] - m[4] * m[10],
      m[4] * m[9] - m[5] * m[8],
      m[2] * m[9] - m[1] * m[10],
      m[0] * m[10] - m[2] * m[8],
      m[1] * m[8] - m[0] * m[9],
      m[1] * m[6] - m[2] * m[5],
      m[2] * m[4] - m[0] * m[6],
      m[0] * m[5] - m[1] * m[4],
    ]
    // keep the offset out of float32 vertex storage, even for distant nodes.
    let cx = 0,
      cy = 0,
      cz = 0
    for (let i = 0; i < vertices.length; i += 9) {
      const x = vertices[i],
        y = vertices[i + 1],
        z = vertices[i + 2]
      vertices[i] = m[0] * x + m[4] * y + m[8] * z
      vertices[i + 1] = m[1] * x + m[5] * y + m[9] * z
      vertices[i + 2] = m[2] * x + m[6] * y + m[10] * z
      cx += vertices[i]
      cy += vertices[i + 1]
      cz += vertices[i + 2]
    }
    const center = count && !skin ? [cx / count, cy / count, cz / count] : [0, 0, 0]
    if (normal === undefined)
      for (let i = 0; i < indices.length; i += 3) {
        const a = indices[i] * 9
        const b = indices[i + 1] * 9
        const c = indices[i + 2] * 9
        const u0 = vertices[b] - vertices[a]
        const u1 = vertices[b + 1] - vertices[a + 1]
        const u2 = vertices[b + 2] - vertices[a + 2]
        const v0 = vertices[c] - vertices[a]
        const v1 = vertices[c + 1] - vertices[a + 1]
        const v2 = vertices[c + 2] - vertices[a + 2]
        const fx = u1 * v2 - u2 * v1
        const fy = u2 * v0 - u0 * v2
        const fz = u0 * v1 - u1 * v0
        for (let k = 0; k < 3; k++) {
          const corner = indices[i + k] * 9 + 3
          vertices[corner] += fx
          vertices[corner + 1] += fy
          vertices[corner + 2] += fz
        }
      }

    let squared = 0
    for (let i = 0; i < count; i++) {
      const o = i * 9
      vertices[o] -= center[0]
      vertices[o + 1] -= center[1]
      vertices[o + 2] -= center[2]
      const x = vertices[o],
        y = vertices[o + 1],
        z = vertices[o + 2]
      squared = Math.max(squared, x * x + y * y + z * z)
      const sx = vertices[o + 3]
      const sy = vertices[o + 4]
      const sz = vertices[o + 5]
      const nx = normal === undefined ? sx : n[0] * sx + n[1] * sy + n[2] * sz
      const ny = normal === undefined ? sy : n[3] * sx + n[4] * sy + n[5] * sz
      const nz = normal === undefined ? sz : n[6] * sx + n[7] * sy + n[8] * sz
      const inverse = 1 / (Math.sqrt(nx * nx + ny * ny + nz * nz) || 1)
      vertices[o + 3] = nx * inverse
      vertices[o + 4] = ny * inverse
      vertices[o + 5] = nz * inverse
      if (rgba && alpha) {
        vertices[o + 6] = rgba[i * 4]
        vertices[o + 7] = rgba[i * 4 + 1]
        vertices[o + 8] = rgba[i * 4 + 2]
        alpha[i] = rgba[i * 4 + 3]
      } else if (color === undefined)
        vertices[o + 6] = vertices[o + 7] = vertices[o + 8] = 1
    }
    const determinant = m[0] * n[0] + m[4] * n[3] + m[8] * n[6]
    if (determinant < 0)
      for (let i = 0; i < indices.length; i += 3)
        [indices[i + 1], indices[i + 2]] = [indices[i + 2], indices[i + 1]]

    const radius = Math.sqrt(squared)
    const mesh = meshStore.register(
      { vertices, indices, radius, uv: uvs, custom, uv1, alpha, skin },
      asset,
    )
    held.push(mesh)
    return { mesh, center, m, material: material.id, materialName: source?.name }
  }

  // one basis per rigid primitive. each part keeps its own hold and offset.
  const rigid = new Map<Primitive, ReturnType<typeof bake>>()
  const part = (
    primitive: Primitive,
    m: number[],
    nodes: readonly GlbNode[],
    skin?: Geometry['skin'],
  ) => {
    let data = skin ? undefined : rigid.get(primitive)
    if (!data || !sameBasis(data.m, m)) {
      data = bake(primitive, m, skin)
      if (!skin) rigid.set(primitive, data)
    } else {
      hold(data.mesh)
      held.push(data.mesh)
    }
    const { mesh, material, materialName, center } = data
    return {
      mesh,
      material,
      materialName,
      nodes,
      position: [center[0] + m[12], center[1] + m[13], center[2] + m[14]],
    } satisfies GlbPart
  }

  let roots = gltf.scenes?.[gltf.scene ?? 0]?.nodes
  if (!roots) {
    const children = new Set(gltf.nodes.flatMap((node) => node.children ?? []))
    roots = gltf.nodes.flatMap((_, i) => (children.has(i) ? [] : [i]))
  }
  return { gltf, part, roots, read, held }
}
