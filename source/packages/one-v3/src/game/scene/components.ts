import * as d from 'typegpu/data'
import { AssetStore, type AssetOptions, recordOf, touchAsset } from '../assets'
import {
  assetField,
  boolField,
  component,
  entityField,
  enumField,
  js,
  renderComponent,
  tag,
  type Bundle,
} from '../world'
import type { Vec2Tuple, Vec3Tuple, Vec4Tuple } from '../math'
import type { BufferBinding } from './buffers'
import type { TextureBinding } from './texture'
import type { TgpuFn } from 'typegpu'

// transforms and visibility

export const Transform = renderComponent(
  { position: d.vec3f, rotation: d.vec4f, scale: d.vec3f },
  { rotation: [0, 0, 0, 1], scale: [1, 1, 1] },
  'Transform',
)

/** propagated world-space transform computed from Transform + Parent in PostUpdate */
export const GlobalTransform = renderComponent(
  { position: d.vec3f, rotation: d.vec4f, scale: d.vec3f },
  { rotation: [0, 0, 0, 1], scale: [1, 1, 1] },
  'GlobalTransform',
)

export const Model = renderComponent(
  {
    mesh: assetField,
    material: assetField,
    color: d.vec4f,
    emissive: d.f32,
    custom: d.vec4f,
  },
  { color: [1, 1, 1, 1], emissive: 0, custom: [0, 0, 0, 0] },
  'Model',
)

export const InstanceBatch = renderComponent(
  {
    mesh: assetField,
    material: assetField,
    count: d.u32,
    countBuffer: assetField,
    countOffset: d.u32,
  },
  {},
  'Instances',
)

/** marks an emitter so Scene.Particles stays queryable; its kernel and batch are separate components */
export const ParticleEmitter = component({ maxCount: d.u32 }, {}, 'Particles')

export const Layers = renderComponent({ mask: d.u32 }, { mask: 1 }, 'Layers')

/** builds a layer bitmask from 0-based layer indices: Scene.layers(0, 3) === 0b1001 */
export function layers(...indices: number[]): number {
  let mask = 0
  for (const index of indices) mask |= 1 << (index & 31)
  return mask >>> 0
}

export const Hidden = renderComponent({}, {}, 'Hidden')
/** @internal cascaded hidden state from Hidden on self or any ancestor */
export const InheritedHidden = renderComponent({}, {}, 'InheritedHidden')
/** faces the camera while keeping its world position and scale */
export const Billboard = renderComponent({}, {}, 'Billboard')
export const NoShadowCast = renderComponent({}, {}, 'NoShadowCast')
export const NoShadowReceive = renderComponent({}, {}, 'NoShadowReceive')

// lights and shadows

export const DirectionalLight = renderComponent(
  {
    color: d.vec3f,
    illuminance: d.f32,
    angularSize: d.f32,
    layers: d.u32,
  },
  {
    color: [1, 1, 1],
    illuminance: 10_000,
    angularSize: 0.0093,
    layers: 0xffffffff,
  },
  'DirectionalLight',
)

export const PointLight = renderComponent(
  {
    color: d.vec3f,
    intensity: d.f32,
    range: d.f32,
    radius: d.f32,
    layers: d.u32,
  },
  {
    color: [1, 0.88, 0.72],
    intensity: 800,
    range: 10,
    radius: 0,
    layers: 0xffffffff,
  },
  'PointLight',
)

export const SpotLight = renderComponent(
  {
    color: d.vec3f,
    intensity: d.f32,
    range: d.f32,
    radius: d.f32,
    inner: d.f32,
    outer: d.f32,
    layers: d.u32,
  },
  {
    color: [1, 1, 1],
    intensity: 1200,
    range: 15,
    radius: 0,
    inner: 0,
    outer: Math.PI / 4,
    layers: 0xffffffff,
  },
  'SpotLight',
)

export const AreaLight = renderComponent(
  { color: d.vec3f, intensity: d.f32, size: d.vec2f, twoSided: boolField, layers: d.u32 },
  { color: [1, 1, 1], intensity: 800, twoSided: false, layers: 0xffffffff },
  'AreaLight',
)

export const Shadow = renderComponent(
  {
    size: d.u32,
    bias: d.f32,
    normalBias: d.f32,
    softness: d.f32,
    filter: enumField('hard', 'pcf', 'pcss'),
    casters: d.u32,
    update: enumField('always', 'moved', 'once'),
    priority: d.f32,
  },
  {
    size: 1024,
    bias: 1,
    normalBias: 1.5,
    softness: 1,
    filter: 'pcf',
    casters: 0xffffffff,
    update: 'always',
    priority: 0,
  },
  'Shadow',
)

export const Cascades = renderComponent(
  {
    count: d.u32,
    distance: d.f32,
    split: d.f32,
    blend: d.f32,
  },
  { count: 3, distance: 60, split: 0.6, blend: 0.1 },
  'Cascades',
)

export const ShadowBounds = renderComponent(
  { center: d.vec3f, radius: d.f32 },
  { center: [0, 0, 0], radius: 16 },
  'ShadowBounds',
)

// cameras

export const PerspectiveCamera = renderComponent(
  {
    fov: d.f32,
    near: d.f32,
    far: d.f32,
    viewOffset: d.vec2f,
    clipPlane: d.vec4f,
  },
  {
    fov: 0.75,
    near: 0.05,
    far: 1000,
    viewOffset: [0, 0],
    clipPlane: [0, 0, 0, 0],
  },
  'PerspectiveCamera',
)

export const OrthographicCamera = renderComponent(
  {
    height: d.f32,
    near: d.f32,
    far: d.f32,
  },
  { height: 20, near: 0.05, far: 1000 },
  'OrthographicCamera',
)

export const Camera = renderComponent(
  {
    order: d.i32,
    target: assetField,
    viewport: d.vec4f,
    renderScale: d.f32,
    layers: d.u32,
    volumes: d.u32,
    clear: enumField('sky', 'color', 'depth', 'none'),
    clearColor: d.vec4f,
    every: d.u32,
    shadowsFrom: entityField,
    material: assetField,
  },
  {
    order: 0,
    target: 0,
    viewport: [0, 0, 1, 1],
    renderScale: 1,
    layers: 0xffffffff,
    volumes: 0xffffffff,
    clear: 'sky',
    clearColor: [0, 0, 0, 1],
    every: 1,
    shadowsFrom: 0,
    material: 0,
  },
  'Camera',
)

// environment, volumes and post-processing look components

export const Volume = renderComponent(
  {
    shape: enumField('global', 'box', 'sphere'),
    extent: d.vec3f,
    blend: d.f32,
    weight: d.f32,
    priority: d.f32,
    layers: d.u32,
  },
  {
    shape: 'global',
    extent: [1, 1, 1],
    blend: 0,
    weight: 1,
    priority: 0,
    layers: 0xffffffff,
  },
  'Volume',
)

export const Sky = renderComponent(
  {
    zenith: d.vec3f,
    horizon: d.vec3f,
    ground: d.vec3f,
    clouds: d.f32,
    cloudSpeed: d.vec2f,
  },
  {
    zenith: [0.18, 0.35, 0.7],
    horizon: [0.95, 0.75, 0.55],
    ground: [0.25, 0.2, 0.15],
    clouds: 0.5,
    cloudSpeed: [0.007, 0.004],
  },
  'Sky',
)

export const Ambient = renderComponent(
  {
    color: d.vec3f,
    intensity: d.f32,
    hemisphere: boolField,
  },
  {
    color: [1, 1, 1],
    intensity: 1000,
    hemisphere: true,
  },
  'Ambient',
)

// image-based light from the resolved Sky: diffuse and roughness-filtered specular
export const EnvironmentLight = renderComponent(
  {
    diffuse: d.f32,
    specular: d.f32,
    intensity: d.f32,
  },
  { diffuse: 1, specular: 1, intensity: 1 },
  'EnvironmentLight',
)

export const Fog = renderComponent(
  {
    color: d.vec3f,
    near: d.f32,
    far: d.f32,
    density: d.f32,
    height: d.f32,
    falloff: d.f32,
    sunScatter: d.f32,
  },
  {
    color: [0.7, 0.8, 0.9],
    near: 30,
    far: 120,
    density: 0,
    height: 0,
    falloff: 0.25,
    sunScatter: 0.15,
  },
  'Fog',
)

export const VolumetricFog = renderComponent(
  { density: d.f32, anisotropy: d.f32, steps: d.u32 },
  { steps: 16 },
  'VolumetricFog',
)

export const Exposure = renderComponent(
  {
    ev100: d.f32,
    compensation: d.f32,
  },
  { ev100: 9.7, compensation: 0 },
  'Exposure',
)

export const Bloom = renderComponent(
  {
    intensity: d.f32,
    threshold: d.f32,
    knee: d.f32,
    radius: d.f32,
  },
  { intensity: 0.18, threshold: 1.0, knee: 0.5, radius: 1.0 },
  'Bloom',
)

export const Tonemap = renderComponent(
  {
    curve: enumField('aces', 'agx', 'khronos', 'reinhard', 'none'),
  },
  { curve: 'aces' },
  'Tonemap',
)

export const AmbientOcclusion = renderComponent(
  { radius: d.f32, intensity: d.f32 },
  { radius: 0.75, intensity: 1 },
  'AmbientOcclusion',
)

export const ColorGrade = renderComponent(
  {
    temperature: d.f32,
    tint: d.f32,
    saturation: d.f32,
    contrast: d.f32,
    lift: d.vec3f,
    gamma: d.vec3f,
    gain: d.vec3f,
    lut: assetField,
  },
  {
    temperature: 0,
    tint: 0,
    saturation: 1,
    contrast: 1,
    lift: [0, 0, 0],
    gamma: [1, 1, 1],
    gain: [1, 1, 1],
    lut: 0,
  },
  'ColorGrade',
)

export const Vignette = renderComponent(
  { intensity: d.f32, smoothness: d.f32, color: d.vec3f },
  { intensity: 0.4, smoothness: 0.5, color: [0, 0, 0] },
  'Vignette',
)

export const FilmGrain = renderComponent(
  { intensity: d.f32, size: d.f32 },
  { intensity: 0.1, size: 1 },
  'FilmGrain',
)

export const DepthOfField = renderComponent(
  { focus: d.f32, aperture: d.f32 },
  {},
  'DepthOfField',
)

export const MotionBlur = renderComponent(
  { intensity: d.f32 },
  { intensity: 1 },
  'MotionBlur',
)

export const PlanarReflection = renderComponent(
  {
    scale: d.f32,
    layers: d.u32,
    clipBias: d.f32,
  },
  { scale: 0.5, layers: 0xffffffff, clipBias: 0.01 },
  'PlanarReflection',
)

/** forward screen-space reflections layered over reflection probes and sky IBL */
export const ScreenSpaceReflections = renderComponent(
  {
    intensity: d.f32,
    maxDistance: d.f32,
    thickness: d.f32,
    maxRoughness: d.f32,
    steps: d.u32,
  },
  { intensity: 1, maxDistance: 16, thickness: 0.35, maxRoughness: 0.55, steps: 16 },
  'ScreenSpaceReflections',
)

// picking and input targeting

export const PickableRaw = renderComponent(
  {
    shape: enumField('cylinder', 'box', 'plane'),
    radius: d.f32,
    height: d.f32,
    halfExtents: d.vec3f,
    size: d.vec2f,
    offset: d.vec3f,
  },
  {
    shape: 'cylinder',
    radius: 0.5,
    height: 1,
    halfExtents: [0.5, 0.5, 0.5],
    size: [1, 1],
    offset: [0, 0, 0],
  },
  'Pickable',
)

export type PickableInit =
  | { shape: 'box'; halfExtents: Vec3Tuple; offset?: Vec3Tuple }
  | { shape: 'plane'; size: Vec2Tuple; offset?: Vec3Tuple }
  | { shape?: 'cylinder'; radius?: number; height?: number; offset?: Vec3Tuple }

const pickableFn = (init?: PickableInit): Bundle => {
  if (init && init.shape === 'box') {
    return PickableRaw({
      shape: 'box',
      halfExtents: init.halfExtents,
      offset: init.offset ?? [0, 0, 0],
    })
  }
  if (init && init.shape === 'plane') {
    return PickableRaw({
      shape: 'plane',
      size: init.size,
      offset: init.offset ?? [0, 0, 0],
    })
  }
  return PickableRaw({
    shape: 'cylinder',
    radius: init?.radius ?? 0.5,
    height: init?.height ?? 1,
    offset: init?.offset ?? [0, 0, 0],
  })
}
Object.defineProperty(pickableFn, 'name', { value: PickableRaw.name, configurable: true })

/** joins hit testing with a cylinder (default), box, or plane shape */
export const Pickable = Object.assign(pickableFn, {
  kind: PickableRaw.kind,
  id: PickableRaw.id,
  fields: PickableRaw.fields,
})

export const PointerBackground = tag('PointerBackground')
export const PointerTarget = renderComponent(
  { capture: boolField },
  { capture: true },
  'PointerTarget',
)

/** gives a pickable entity a name for assistive technology */
export const Accessible = js<{ label: string }>('Accessible')

// geometry & material assets backed by the unified Assets server

/** interleaved position, normal and linear colour (9 floats/vertex), plus optional uv & custom */
export type Geometry = {
  vertices: Float32Array
  indices: Uint32Array
  radius: number
  uv?: Float32Array
  custom?: Float32Array
  skin?: { joints: Uint16Array; weights: Float32Array }
}

export type MeshGeometry = Geometry & { uv1?: Float32Array; alpha?: Float32Array }

export type SceneReads = { sceneDepth?: boolean; sceneColor?: boolean }

export type AlphaMode = 'opaque' | 'mask' | 'blend' | 'premultiplied' | 'add' | 'multiply'

type MaterialTextures = {
  colorTexture?: number
  ormTexture?: number
  normalTexture?: number
  normalScale?: number
  /** tiled high-frequency normal map blended over the base normal with automatic distance fade */
  detailNormalTexture?: number
  /** UV repeat scale for detailNormalTexture. default 8 */
  detailScale?: number
  /** normal blend weight for detailNormalTexture. default 0.35 */
  detailStrength?: number
  emissiveTexture?: number
  textures?: readonly TextureBinding[]
  buffers?: readonly BufferBinding[]
}

export type MaterialOptions = MaterialTextures & {
  shading?: 'lit' | 'unlit'
  color?: Vec4Tuple
  roughness?: number
  metalness?: number
  emissive?: Vec3Tuple
  alpha?: AlphaMode
  alphaCutoff?: number
  /** 0–1: share of light passing through, refracting the opaque scene behind (glTF KHR_materials_transmission). transmissive surfaces never write depth */
  transmission?: number
  /** index of refraction (glTF KHR_materials_ior). default 1.5 */
  ior?: number
  /** depth of the volume behind the surface in world units; 0 is thin (glTF KHR_materials_volume) */
  thickness?: number
  /** tint light reaches after crossing attenuationDistance of the volume */
  attenuationColor?: Vec3Tuple
  /** world distance at which transmitted light reaches attenuationColor. default Infinity */
  attenuationDistance?: number
  /** 0–1: a clear lacquer layer over the base (glTF KHR_materials_clearcoat) */
  clearcoat?: number
  clearcoatRoughness?: number
  /** 0–1: scales a non-metal's reflectance at normal incidence (glTF KHR_materials_specular). default 1 */
  specular?: number
  /** scales the environment light this material receives. default 1 */
  environmentIntensity?: number
  /** false draws display colours: exposure applies, tone mapping and grading don't (screens, UI, video). default true */
  tonemapped?: boolean
  doubleSided?: boolean
  depthWrite?: boolean
  sort?: number
  /** what a see-through material's surface hook reads of the solid scene behind it, with sampleSceneColor, sampleSceneDepth and distanceBehind */
  reads?: SceneReads
  vertex?: TgpuFn
  /** surface hook: (SurfaceInput) -> Surface */
  surface?: TgpuFn
  /** light hook: (LightInput) -> vec3f, the light this surface reflects toward the eye from one directional, point or spot light; replaces the built-in physically based response. ambient, environment and shadows still come from the scene */
  light?: TgpuFn
}

type MaterialHooks = {
  volume?: TgpuFn
  liquid?: TgpuFn
  ocean?: TgpuFn
  decal?: { angleFade: number; edgeFade: number }
}

export type Material = MaterialTextures &
  MaterialHooks & {
    shading: 'lit' | 'unlit'
    color: [number, number, number, number]
    roughness: number
    metalness: number
    emissive: [number, number, number]
    alpha: AlphaMode
    alphaCutoff: number
    transmission: number
    ior: number
    thickness: number
    attenuationColor: [number, number, number]
    attenuationDistance: number
    clearcoat: number
    clearcoatRoughness: number
    specular: number
    environmentIntensity: number
    tonemapped: boolean
    doubleSided: boolean
    depthWrite: boolean
    sort: number
    reads?: SceneReads
    vertex?: TgpuFn
    surface?: TgpuFn
    light?: TgpuFn
    instances?: {
      source: number
      place: TgpuFn
      /** drawn through a list of instance numbers, one per level of its mesh */
      levels?: boolean
    }
    particles?: { source: number; placement: string; buffer: number }
    /** a camera's own material, compiled for a data target's format or a batch's placement */
    cameraMaterial?: {
      source: number
      format?: GPUTextureFormat
      code?: (code: string) => string
    }
    gltf?: {
      occlusion: number
      strength: number
      uvSets: readonly number[]
    }
  }

function measureGeometry(g: MeshGeometry) {
  const { radius } = g
  if (typeof radius !== 'number' || radius < 0 || !Number.isFinite(Math.fround(radius)))
    throw new RangeError('Scene.mesh requires a finite, nonnegative geometry radius')
  return (
    g.vertices.byteLength +
    g.indices.byteLength +
    (g.uv?.byteLength ?? 0) +
    (g.custom?.byteLength ?? 0) +
    (g.uv1?.byteLength ?? 0) +
    (g.alpha?.byteLength ?? 0) +
    (g.skin ? g.skin.joints.byteLength + g.skin.weights.byteLength : 0)
  )
}

export const meshStore = new AssetStore<MeshGeometry>('mesh', measureGeometry, true)
export const materialStore = new AssetStore<Material>('material', () => 256, true)

export function renderMaterial(id: number) {
  if (recordOf(id)?.kind !== 'material') return undefined
  const entry = materialStore.resolve(id)
  if (!entry) return undefined
  const { instances, particles, cameraMaterial } = entry.value
  let source = entry
  while (true) {
    if (source.value.particles && !recordOf(source.value.particles.buffer))
      return undefined
    const next =
      source.value.cameraMaterial ?? source.value.instances ?? source.value.particles
    if (!next) break
    if (recordOf(next.source)?.kind !== 'material') return undefined
    const parent = materialStore.resolve(next.source)
    if (!parent) return undefined
    source = parent
  }
  return {
    id: entry.id,
    sourceId: source.id,
    value:
      source === entry
        ? entry.value
        : { ...source.value, instances, particles, cameraMaterial },
    version: source.record.version,
  }
}

type MeshLod = {
  mesh: number
  /** drawn while the full mesh covers less than this share of the view's height, from 0 to 1 */
  below: number
}

const lodsOf = new WeakMap<object, readonly MeshLod[]>()

export function mesh(
  geometry: Geometry | (() => Promise<Geometry>),
  { lods, ...options }: AssetOptions & { lods?: readonly MeshLod[] } = {},
): number {
  if (!lods) return meshStore.register(geometry, options)
  const levels = lods.map(({ mesh, below }) => ({ mesh, below }))
  levels.forEach(({ below }, i) => {
    if (i > 6 || !(below > 0 && below <= 1) || (i && below >= levels[i - 1]!.below))
      throw new RangeError(
        'Scene.mesh takes up to 7 lods, whose below values shrink from at most 1 toward 0',
      )
  })
  const id = meshStore.register(geometry, {
    ...options,
    forEachDependency: (visit) => levels.forEach((level) => visit(level.mesh)),
  })
  const record = recordOf(id)
  if (record) lodsOf.set(record, levels)
  return id
}

export function meshLods(id: number) {
  const record = recordOf(id)
  return record && lodsOf.get(record)
}

function clampUnit(value: number, label: string) {
  if (!Number.isFinite(value) || value < 0 || value > 1)
    throw new RangeError(`Scene.material ${label} must be in [0, 1], got ${value}`)
  return value
}

function atLeast(value: number, min: number, label: string, above = false) {
  if (Number.isNaN(value) || value < min || (above && value === min))
    throw new RangeError(
      `Scene.material ${label} must be ${above ? 'above' : 'at least'} ${min}, got ${value}`,
    )
  return value
}

type Response = Pick<
  Material,
  | 'ior'
  | 'thickness'
  | 'attenuationColor'
  | 'attenuationDistance'
  | 'clearcoat'
  | 'clearcoatRoughness'
  | 'specular'
  | 'environmentIntensity'
>

const defaultResponse: Response = {
  ior: 1.5,
  thickness: 0,
  attenuationColor: [1, 1, 1],
  attenuationDistance: Infinity,
  clearcoat: 0,
  clearcoatRoughness: 0,
  specular: 1,
  environmentIntensity: 1,
}

// the uniform-only optical fields, validated over `base`
function response(
  options: Pick<MaterialOptions, keyof Response>,
  base: Response,
): Response {
  const t = options.attenuationColor ?? base.attenuationColor
  return {
    ior: atLeast(options.ior ?? base.ior, 1, 'ior'),
    thickness: atLeast(options.thickness ?? base.thickness, 0, 'thickness'),
    attenuationColor: [t[0], t[1], t[2]],
    attenuationDistance: atLeast(
      options.attenuationDistance ?? base.attenuationDistance,
      0,
      'attenuationDistance',
      true,
    ),
    clearcoat: clampUnit(options.clearcoat ?? base.clearcoat, 'clearcoat'),
    clearcoatRoughness: clampUnit(
      options.clearcoatRoughness ?? base.clearcoatRoughness,
      'clearcoatRoughness',
    ),
    specular: clampUnit(options.specular ?? base.specular, 'specular'),
    environmentIntensity: atLeast(
      options.environmentIntensity ?? base.environmentIntensity,
      0,
      'environmentIntensity',
    ),
  }
}

export function material(options: MaterialOptions = {}, asset?: AssetOptions): number {
  return registerMaterial(options, asset)
}

// the asset sweep visits a shared material once per model. plain materials
// need no callback until a texture or buffer is bound.
function materialDependencies(mat: Material) {
  if (
    !mat.colorTexture &&
    !mat.ormTexture &&
    !mat.normalTexture &&
    !mat.detailNormalTexture &&
    !mat.emissiveTexture &&
    !mat.gltf?.occlusion &&
    !mat.textures?.length &&
    !mat.buffers?.length
  )
    return
  return (visit: (id: number) => void) => {
    if (mat.colorTexture) visit(mat.colorTexture)
    if (mat.ormTexture) visit(mat.ormTexture)
    if (mat.normalTexture) visit(mat.normalTexture)
    if (mat.detailNormalTexture) visit(mat.detailNormalTexture)
    if (mat.emissiveTexture) visit(mat.emissiveTexture)
    if (mat.gltf?.occlusion) visit(mat.gltf.occlusion)
    if (mat.textures) for (const binding of mat.textures) visit(binding.texture)
    if (mat.buffers) for (const binding of mat.buffers) visit(binding.buffer)
  }
}

export function registerMaterial(
  options: MaterialOptions,
  asset?: AssetOptions,
  gltf?: Material['gltf'],
  hooks?: MaterialHooks,
): number {
  const alpha: AlphaMode = options.alpha ?? 'opaque'
  // a transmissive surface draws after opaque ones and refracts them, reading
  // their depth without writing its own
  const transmission = clampUnit(options.transmission ?? 0, 'transmission')
  if (transmission > 0 && options.depthWrite)
    throw new RangeError(
      'Scene.material cannot write depth while transmission is above 0',
    )
  const reads =
    options.reads?.sceneDepth || options.reads?.sceneColor
      ? { ...options.reads }
      : undefined
  if (reads && transmission === 0 && (alpha === 'opaque' || alpha === 'mask'))
    throw new RangeError(
      `Scene.material reads the scene behind it only when it is see-through, not alpha: '${alpha}'`,
    )
  if (reads && options.depthWrite)
    throw new RangeError('Scene.material cannot write depth while it reads the scene')
  const tonemapped = options.tonemapped ?? true
  // transmission and water read the opaque scene before the display layer exists, and
  // multiply has nothing beneath it in the layer
  if (!tonemapped && (transmission > 0 || reads || hooks?.liquid || alpha === 'multiply'))
    throw new RangeError(
      'Scene.material cannot skip tone mapping on a transmissive, water or multiply material, or one that reads the scene',
    )
  const roughness = clampUnit(options.roughness ?? 0.8, 'roughness')
  const metalness = clampUnit(options.metalness ?? 0, 'metalness')
  const alphaCutoff = clampUnit(options.alphaCutoff ?? 0.5, 'alphaCutoff')
  const c = options.color ?? [1, 1, 1, 1]
  const e = options.emissive ?? [0, 0, 0]
  const mat: Material = {
    shading: options.shading ?? 'lit',
    color: [c[0], c[1], c[2], c[3]],
    colorTexture: options.colorTexture,
    ormTexture: options.ormTexture,
    normalTexture: options.normalTexture,
    normalScale: options.normalScale,
    detailNormalTexture: options.detailNormalTexture,
    detailScale: options.detailScale,
    detailStrength: options.detailStrength,
    emissiveTexture: options.emissiveTexture,
    textures: options.textures?.map(({ slot, texture }) => ({ slot, texture })),
    buffers: options.buffers?.map(({ slot, buffer }) => ({ slot, buffer })),
    roughness,
    metalness,
    emissive: [e[0], e[1], e[2]],
    alpha,
    alphaCutoff,
    transmission,
    ...response(options, defaultResponse),
    tonemapped,
    doubleSided: options.doubleSided ?? false,
    depthWrite:
      options.depthWrite ??
      (transmission === 0 && (alpha === 'opaque' || alpha === 'mask')),
    sort: options.sort ?? 0,
    reads,
    vertex: options.vertex,
    surface: options.surface,
    light: options.light,
    ...hooks,
    gltf,
  }
  return materialStore.register(mat, {
    ...asset,
    forEachDependency: materialDependencies(mat),
  })
}

export type MaterialUpdate = MaterialTextures &
  Response &
  Pick<Material, 'color' | 'roughness' | 'metalness' | 'emissive' | 'alphaCutoff'>

// touching a material republishes the scene's GPU assets to the native player.
function applyMaterial<T extends Partial<MaterialUpdate>>(mat: T, values: Partial<T>) {
  let changed = false
  for (const key in values) {
    const value = values[key]
    const current = mat[key]
    if (value === undefined || Object.is(current, value)) continue
    if (
      Array.isArray(value) &&
      Array.isArray(current) &&
      value.length === current.length &&
      current.every((item, i) => Object.is(item, value[i]))
    )
      continue
    Object.assign(mat, { [key]: value })
    changed = true
  }
  return changed
}

export function setMaterial(id: number, update: Partial<MaterialUpdate>) {
  const mat = materialStore.get(id)
  if (!mat) return
  const { color, emissive, roughness, metalness, alphaCutoff } = update
  const changed = applyMaterial<MaterialUpdate>(mat, {
    color: color && [color[0], color[1], color[2], color[3]],
    emissive: emissive && [emissive[0], emissive[1], emissive[2]],
    roughness: roughness === undefined ? undefined : clampUnit(roughness, 'roughness'),
    metalness: metalness === undefined ? undefined : clampUnit(metalness, 'metalness'),
    alphaCutoff:
      alphaCutoff === undefined ? undefined : clampUnit(alphaCutoff, 'alphaCutoff'),
    colorTexture: update.colorTexture,
    ormTexture: update.ormTexture,
    normalTexture: update.normalTexture,
    normalScale: update.normalScale,
    detailNormalTexture: update.detailNormalTexture,
    detailScale: update.detailScale,
    detailStrength: update.detailStrength,
    emissiveTexture: update.emissiveTexture,
    textures: update.textures?.map(({ slot, texture }) => ({ slot, texture })),
    buffers: update.buffers?.map(({ slot, buffer }) => ({ slot, buffer })),
    ...response(update, mat),
  })
  if (!changed) return
  const record = recordOf(id)
  if (record) record.forEachDependency ??= materialDependencies(mat)
  touchAsset(id)
}

export const standard = material()
