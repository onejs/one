---
title: "Game rendering"
description: "Entity-driven lights, cascades and shadow atlas, multi-camera viewports, resolution scale and quality tiers, look volumes, standard PBR material hooks, post-processing, GPU particles, and your own GPU buffers and compute passes."
---

`one/game` renders on the GPU: WebGPU in browsers and Metal on iOS. It has no WebGL or software fallback.

Every light, camera, environment volume, reflection probe, and post effect in `one/game` is an entity with numeric components. The native C++ Frame Core reads the shared ECS columns every frame, computes hierarchy transforms, blends volumes, fits shadow cascades, packs the shadow atlas, clusters lights on the GPU, culls every view, and issues indirect draws.

## Layers and shadow tags

```typescript
Scene.Layers({ mask: number })             // default when absent: layer 0 (mask 1)
Scene.layers(...indices: number[]): number // Scene.layers(0, 3) === 0b1001
Scene.Hidden()                             // cascades to descendants
Scene.Billboard()
Scene.NoShadowCast()
Scene.NoShadowReceive()
```

## Lights and shadows

Lights aim along their `GlobalTransform` forward (`+z`, matching `Scene.turn`). Units are physical by default (lux for directional lights, lumens for point and spot lights). Clustered Forward+ on the GPU supports any number of point and spot lights with GGX/Lambert PBR shading.

```typescript
Scene.DirectionalLight({
  color?: Vec3,          // linear rgb, default [1, 1, 1]
  illuminance?: number,  // lux, default 10_000 (full sun ~100_000, moon ~0.3)
  angularSize?: number,  // radians; > 0 draws a sky disc and softens PCSS (sun ~0.0093)
  layers?: number,
})
Scene.PointLight({
  color?: Vec3, intensity?: number, // lumens, default 800
  range?: number,                   // metres to zero influence, default 10
  radius?: number,                  // emitter size for highlights & soft shadows
  layers?: number,
})
Scene.SpotLight({
  color?: Vec3, intensity?: number, range?: number, radius?: number,
  inner?: number, outer?: number,   // half-angles in radians (default 0, π/4)
  layers?: number,
})
Scene.AreaLight({ color?: Vec3, intensity?: number, size: Vec2, twoSided?: boolean, layers?: number })

Scene.Shadow({
  size?: 256 | 512 | 1024 | 2048 | 4096, // default 1024 (2048 directional)
  bias?: number,                         // depth bias in texels, default 1
  normalBias?: number,                   // normal bias in texels, default 1.5
  softness?: number,                     // filter radius in texels, default 1
  filter?: 'hard' | 'pcf' | 'pcss',      // default 'pcf'
  casters?: number,                      // layer mask, default all
  update?: 'always' | 'moved' | 'once',  // default 'always'; 'moved' caches static shadows
  priority?: number,                     // atlas eviction priority, default 0
})
Scene.Cascades({ count?: 1 | 2 | 3 | 4, distance?: number, split?: number, blend?: number })
Scene.ShadowBounds({ center: Vec3, radius: number }) // stable sphere bounds instead of cascades
```

Helpers: `Scene.lookAt(eye, target, up?)`, `Scene.aim(direction, up?)`, `Scene.turn(yaw, pitch?, roll?)`, `Scene.kelvin(temperature)`, `Scene.color(hex, alpha?)`, `Scene.relativeTo(world, dst, src, entry, exit)`.

An area light emits from a rectangle in its local XY plane. `size` is its width and height in metres before transform scale. `intensity` defaults to 800 lumens, and `color` defaults to white. Emission points along local +Z by default. `twoSided: true` splits the flux across both faces.

## Cameras, render targets, and `Scene.View`

```typescript
Scene.PerspectiveCamera({ fov?: number, near?: number, far?: number, viewOffset?: Vec2, clipPlane?: Vec4 })
Scene.OrthographicCamera({ height: number, near?: number, far?: number })
Scene.Camera({
  order?: number,            // lower renders first, default 0
  target?: number,           // renderTarget asset id; 0 presents on View
  viewport?: Vec4,           // [x, y, w, h] fractions, default [0, 0, 1, 1]
  renderScale?: number,      // per-camera resolution scale multiplier
  layers?: number,
  volumes?: number,
  clear?: 'sky' | 'color' | 'depth' | 'none',
  clearColor?: Vec4,
  every?: number,            // render every nth display frame, default 1
  shadowsFrom?: number,      // camera entity whose cascades to reuse
  material?: number,         // draw every model with this material instead of its own
})

Scene.renderTarget(options?: {
  size?: Vec2, scale?: number, hdr?: boolean, depth?: boolean, mipmaps?: boolean,
  format?: TextureFormat,
} & AssetOptions): number

Scene.ray(world: World, camera: number, viewport: Vec2): Ray | null
Scene.project(world: World, camera: number, point: Vec3): Vec2 | null

<Scene.View
  world={world}
  cameras={main | [main, minimap]}
  quality={Scene.quality.high}
  present="continuous" | "on-demand"
  onFrame={(stats: FrameStats) => void}
  onReady={() => void}
  onError={(error: Error) => void}
/>
```

With `present="on-demand"`, an idle view draws zero frames until a render column changes, pointer/input arrives, an animation ticks, or `world.requestRender()` is called.

`onReady` fires once per mount, on the first presented frame drawn after a tick in which every asset the world reaches had loaded and no renderer feature (environment, reflection probes, post passes) was still loading. The bounced light of [`LightProbes`](#environment-and-look-volumes) is the exception: it is built after `onReady` so the scene appears sooner, and arrives a moment later. Use it to swap a placeholder image for the live view without a flash. A world that is empty at mount is ready on its first frame, so spawn its contents before mounting. `onError` receives a missing WebGPU, a renderer that fails to start or loses its device, a lazy renderer feature that fails, and the first asset that fails to load, which also ends the wait for `onReady`. Without `onError` the view logs these to the console.

A render target is a texture asset. Pass its ID to `Camera.target` to write it and to a material texture field or slot to sample it. A camera sees the last completed draw to the target, so order the writer before the reader to sample the current frame. `size` defaults to the View's backing size, and `scale` multiplies it. HDR targets store exposed linear values before tonemapping. `depth` defaults to `true` and lets cameras sharing a target retain its depth between draws. A skipped camera leaves its target available for sampling, and `mipmaps` updates the smaller levels when the camera renders.

Set a camera's `material` to draw everything it sees with that one material, for a normals view, a depth or id pass, or a flat silhouette. The model's transform, skinning and `Instances` placement still apply. Its own vertex hook, textures and alpha cutout do not, and the draw is not sorted, so use an opaque material.

`format` picks what a target stores, from the formats a [writable texture](#buffers-and-compute) can have. A camera without a `material` writes exposed linear values to it, as `hdr` does. When every camera that draws to the target has a `material`, the target holds that material's own values, one sample per pixel: no lights, exposure, fog, tone mapping or bloom, and negative values survive in the float formats. Use an unlit material whose `surface` returns the value as its `color`. An `r32uint` target needs such a camera, and stores `u32(color.r)`, which is exact up to 2^24. Read the target through a `Scene.textureSlot` of the same format, in a material, an effect or a kernel. `mipmaps` needs `rgba8unorm` or `rgba16float`.

```typescript
const write = GPU.fn([Scene.SurfaceInput], Scene.Surface)`(input: SurfaceInput) -> Surface {
  return Surface(vec4f(input.normal, 1.0), input.normal, 1.0, 0.0, vec3f(0.0), 1.0);
}`.$uses({ SurfaceInput: Scene.SurfaceInput, Surface: Scene.Surface })

const normals = Scene.renderTarget({ format: 'rgba16float' })
world.spawn(
  Scene.Transform(pose),
  Scene.PerspectiveCamera({ fov: 0.8 }),
  Scene.Camera({ order: -1, target: normals, material: Scene.material({ shading: 'unlit', surface: write }) }),
)
```

## Quality tiers and resolution scaling

```typescript
type Quality = {
  dpr?: number | readonly [number, number]
  renderScale?: number
  pixelBudget?: number
  dynamicScale?: { min: number; max?: number; frameMs: number }
  msaa?: 1 | 4
  antialias?: 'none' | 'taa'
  shadowAtlas?: 1024 | 2048 | 4096 | 8192
  shadowScale?: number
  maxCascades?: 1 | 2 | 3 | 4
  lightsPerCluster?: number
  effects?: 'low' | 'medium' | 'high'
  frameRate?: 'display' | 30 | 60 | 120
}

Scene.quality.low | .medium | .high | .ultra
Scene.quality.forDevice(): Quality
```

`dynamicScale` lowers the render resolution, down to `min`, while drawn frames take longer than `frameMs`, and raises it again up to `max` (default `1`) when there is room. It helps when the graphics card is the limit. When your own code fills most of the frame and a smaller image draws no sooner, it goes back to the larger one. `{ min: 0.5, frameMs: 17 }` aims for 60 frames per second.

`antialias: 'taa'` smooths edges with the frames before, and replaces `msaa`. With a `renderScale`, `pixelBudget` or `dynamicScale` that renders below the display's resolution, it rebuilds the image at the full resolution, so `renderScale: 0.5` draws a quarter of the pixels and still looks close to the full size. Without it, a smaller image is stretched. A `Scene.target` is never resized or smoothed.

`FrameStats` reports `draws`, `instances`, `interval`, `sim`, `render`, `renderScale`, `dpr`, `backingSize`, `passes`, `shadowAtlas`, and `assets`.

## Environment and look volumes

Look components attach to a camera entity or to a `Scene.Volume` entity. Native code blends active volumes by priority and weight each frame and applies the camera's own look components last.

```typescript
Scene.Volume({ shape?: 'global' | 'box' | 'sphere', extent?: Vec3, blend?: number, weight?: number, priority?: number, layers?: number })
Scene.Sky({ zenith?: Vec3, horizon?: Vec3, ground?: Vec3, clouds?: number, cloudSpeed?: Vec2 })
Scene.Atmosphere({ rayleigh?: Vec3, mie?: number, mieAnisotropy?: number,
  ozone?: Vec3, groundAlbedo?: Vec3, planetRadius?: number, height?: number })
Scene.Skybox({ texture: number, intensity?: number, rotation?: number })
Scene.Ambient({ color?: Vec3, intensity?: number, hemisphere?: boolean })
Scene.EnvironmentLight({ diffuse?: number, specular?: number, intensity?: number }) // the Sky as diffuse and roughness-filtered specular light
Scene.Fog({ color?: Vec3, near?: number, far?: number, density?: number, height?: number, falloff?: number, sunScatter?: number })
Scene.VolumetricFog({ density: number, anisotropy: number, steps: number })
Scene.ReflectionProbe({ extent?: Vec3, blend?: number, intensity?: number,
  size?: number, update?: 'once' | 'moved' | 'always', layers?: number, volumes?: number })
Scene.LightProbes({ counts?: Vec3, extent?: Vec3, blend?: number, intensity?: number,
  update?: 'once' | 'moved' | 'always', layers?: number })
Scene.PlanarReflection({ scale?: number, layers?: number, clipBias?: number })
Scene.ScreenSpaceReflections({ intensity?: number, maxDistance?: number, thickness?: number,
  maxRoughness?: number, steps?: number })
```

`Skybox` takes a cube texture. `rotation` is yaw in radians, and `intensity` scales its linear color. The camera's own skybox takes precedence over volumes. Otherwise the highest active volume priority selects the skybox, with weight breaking ties and blending it over the resolved sky.

`Atmosphere` uses the first directional light as its sun. Rayleigh, Mie and ozone coefficients are per metre. The defaults describe an Earth-sized planet with an 80 km atmosphere. The world Y axis is up, and the camera's Y coordinate is the altitude. Enable `EnvironmentLight` to let skyboxes and atmosphere light materials.

Volumetric fog integrates light and shadows between the camera and opaque scene depth before transparents draw. `density` is extinction per metre. Positive `anisotropy` scatters light forward, negative values scatter it backward, and zero scatters evenly. `steps` is rounded and clamped to 1–64. The look blends through `Scene.Volume` and can be overridden on the camera.

A reflection probe's `Transform` position is its capture origin. `extent` is the half-size of its world-space box, and `blend` is the distance the probe fades outside that box. The renderer captures up to four active probes in entity order. Each captures opaque geometry and sky on its `layers` under the look volumes on its `volumes`, as a camera does, and lights the cameras that see the probe entity's own `Layers`, so a probe can capture a set no camera draws. `EnvironmentLight.specular` samples the result with box projection and roughness filtering. `size` defaults to 128 and is rounded down to a power of two between 32 and 512. `'once'` caches the capture, `'moved'` refreshes when the probe or its shadow casters move, and `'always'` refreshes each scene frame.

`LightProbes` lights a room or a level with the light its surfaces bounce onto each other. Spawn it with a `Transform` at the center of the space. `extent` is the half-size of its world-space box, `counts` is how many probes stand along each axis, and `blend` is the distance it fades outside the box.

```typescript
world.spawn(
  Scene.Transform({ position: [0, 2, 0] }),
  Scene.LightProbes({ extent: [8, 2, 5], counts: [8, 3, 6] }),
)
```

Inside the box, materials take their diffuse ambient light from the probes instead of from `Ambient` and `EnvironmentLight.diffuse`. Each probe captures the color, normal, distance and emission of the opaque surfaces on its `layers`, then relights them every few frames with the scene's current lights and shadows, so a moving or changing light needs no new capture. `'moved'` captures again when something that casts a shadow moves, `'once'` keeps the first capture, and `'always'` keeps capturing. The first capture draws four probes a frame and the volume takes effect when it finishes. Later ones draw one probe a frame.

Space probes one to two meters apart indoors, with at least one on each side of every wall. A view lights from up to four volumes and 1,024 probes in entity order, and skips a volume that would pass that. The volume lights the cameras that see its entity's own `Layers`.

## Materials, textures, and shader hooks

One metallic-roughness PBR material with composable TypeGPU `vertex`, `surface` and `light` hooks. Water, ocean, and volumetric shaders live in `Scene.materials.water`, `Scene.materials.ocean`, and `Scene.materials.volume`.

```typescript
Scene.material(options?: {
  shading?: 'lit' | 'unlit',
  color?: Vec4, colorTexture?: number,
  roughness?: number, metalness?: number,
  ormTexture?: number, normalTexture?: number, normalScale?: number,
  detailNormalTexture?: number, detailScale?: number, detailStrength?: number,
  emissive?: Vec3, emissiveTexture?: number,
  clearcoat?: number, clearcoatRoughness?: number,
  transmission?: number, ior?: number, thickness?: number,
  attenuationColor?: Vec3, attenuationDistance?: number,
  specular?: number, environmentIntensity?: number, tonemapped?: boolean,
  alpha?: 'opaque' | 'mask' | 'blend' | 'premultiplied' | 'add' | 'multiply',
  alphaCutoff?: number, doubleSided?: boolean, depthWrite?: boolean, sort?: number,
  reads?: { sceneDepth?: boolean, sceneColor?: boolean },
  vertex?: TgpuFn<(input: typeof Scene.VertexInput) => typeof Scene.VertexOutput>,
  surface?: TgpuFn<(input: typeof Scene.SurfaceInput) => typeof Scene.Surface>,
  light?: TgpuFn<(input: typeof Scene.LightInput) => typeof GPU.vec3f>,
  textures?: readonly TextureBinding[],
}, asset?: AssetOptions): number

Scene.mesh(geometry: Geometry | (() => Promise<Geometry>), options?: AssetOptions & {
  lods?: readonly { mesh: number, below: number }[] }): number
Scene.setMaterial(id: number, update: Partial<MaterialUpdate>): void
Scene.texture(source: TextureSource | (() => Promise<TextureSource>), options?: TextureOptions & AssetOptions): number
Scene.writeTexture(id: number, source: TextureWriteSource): void
Scene.textureSlot(kind?: '2d' | 'cube' | '3d'): TextureSlot
Scene.Model({ mesh: number, material: number, color?: Vec4, emissive?: number, custom?: Vec4 })
Scene.materials.water(options?: WaterOptions, asset?: AssetOptions): number
Scene.materials.ocean(options?: WaterOptions & { ocean?: TgpuFn }, asset?: AssetOptions): number
Scene.materials.volume(options: { volume: TgpuFn, color?: Vec4, sort?: number, vertex?: TgpuFn,
  doubleSided?: boolean, alpha?: 'blend' | 'premultiplied' | 'add' }, asset?: AssetOptions): number
Scene.materials.decal(options?: DecalOptions, asset?: AssetOptions): number
Scene.Decal({ material: number, color?: Vec4, emissive?: number, custom?: Vec4 })
Scene.decalMesh(): number
```

```typescript
type TextureExternalImage = ImageBitmap | HTMLCanvasElement | OffscreenCanvas | HTMLVideoElement
type TextureSource =
  | string
  | Uint8Array
  | TextureExternalImage
  | { width: number; height: number; depth?: number; data?: ArrayBufferView }
type TextureWriteSource =
  | TextureExternalImage
  | { width: number; height: number; data: ArrayBufferView }
type TextureOptions = {
  kind?: '2d' | 'cube' | '3d'
  colorSpace?: 'linear' | 'srgb'
  mipmaps?: boolean
  format?: TextureFormat
  sampler?: { addressModeU?, addressModeV?, addressModeW?, minFilter?, magFilter?, mipmapFilter? }
}
type TextureBinding = { slot: TextureSlot; texture: number }
```

Texture strings are URLs. Bytes can contain a PNG or JPEG, and the object form accepts tightly packed pixels matching `format` (RGBA8 when omitted) or no `data` for an empty GPU texture. `kind` defaults to `'2d'`. Cube textures use six consecutive square layers in `+X`, `-X`, `+Y`, `-Y`, `+Z`, `-Z` order. For 3D textures, `depth` is the number of slices. Mipmaps default on for 2D and cube textures. Sampler fields use WebGPU values.

`Scene.writeTexture` replaces an existing loaded, uncompressed 2D texture in place from pixels or an external image surface (recreating the GPU texture if its dimensions changed and rebuilding mipmaps when enabled). It keeps a reference to `source` until the texture uploads or re-uploads, so keep external images open and pixel buffers unchanged until the next write or asset release. Same-size writes do not wake a `present="on-demand"` view by themselves; call `world.requestRender()`. Canvas and video are web sources, while native targets accept `ImageBitmap` (IOSurface-backed on Apple platforms) and pixel buffers.

A URL or bytes can also be a KTX2 file with Basis Universal data, and `Scene.glb` reads models that use them through `KHR_texture_basisu`. Such a texture stays compressed on the GPU, where it takes a quarter of the memory of a PNG or JPEG. Its width and height must divide by 4, and its mipmaps come from the file, so encode them in, for example with `basisu -ktx2 -uastc -mipmap texture.png`. The converter loads the first time a game uses such a file. KTX2 works on the web, iOS and Android. macOS and the browser simulator do not have the converter yet.

Give a mesh simpler versions of itself in `lods`, and each camera draws the one that suits how large the model appears to it. `below` is a share of the view's height, from 0 to 1. The first level draws while the full mesh's bounding sphere covers less than its `below`, and each later level needs a smaller one.

```typescript
const rock = Scene.mesh(full, {
  lods: [
    { mesh: Scene.mesh(half), below: 0.25 },
    { mesh: Scene.mesh(rough), below: 0.05 },
  ],
})
```

In a scene whose models add up to a million triangles or more, the renderer also skips models that are fully hidden behind others, such as rooms behind a wall. It is automatic and does not change the picture. Shadows still include them, and see-through models and `Instances` are always drawn.

This works for `Model` and for each instance of `Instances`, and shadows use the level the camera picked. A mesh takes up to seven lods, and a level that is still loading is replaced by the one above it. Blended materials, and `Instances` whose `count` is on the GPU, always draw the full mesh.

Color and emissive maps default to sRGB. ORM maps use occlusion, roughness and metalness in R, G and B. ORM, normal and custom maps default to linear. `colorSpace` overrides the default. `Scene.textureSlot` returns a `kind`, a typed `texture` slot and a typed `sampler` slot. Read the slots as `slot.texture.$` and `slot.sampler.$` in a TypeGPU hook, and assign the texture asset through the material's `textures` array. `Scene.glb` imports glTF 2.0 material factors, textures and samplers, with `TEXCOORD_0` and `TEXCOORD_1`.

The vertex hook receives world position and normal after hierarchy and billboard placement, the `local` position in the mesh's own space (after skinning), and the `transform` matrix that takes `local` to `world`, composed with any `Instances` placement. Displace `local` and multiply by `transform` to move a vertex in the model's own space. `instance` contains the model's `custom` value. Blended materials draw after opaque and masked geometry while testing depth. Depth writes default to off for blends, and lower `sort` values draw earlier within the transparent pass. Premultiplied output multiplies the shaded RGB by alpha before blending.

The `light` hook returns the direct light reflected toward the eye. It runs once per directional, point or spot light and once per sample of a rectangular area light. `Scene.LightInput` carries the surface's `albedo`, `normal`, `view`, `world`, `roughness` and `metalness`. The light's `direction` points toward it. Its `color` includes intensity, distance, cone falloff and sample weight. Multiply by `shadow` for visibility from 0 to 1. Area samples have `shadow = 1` and a roughness adjusted for the sample footprint. Ambient light, environment reflections, probe lighting and clearcoat keep their built-in responses. Unlit materials skip this hook.

### Seeing the scene behind a material

A see-through material can read the solid scene behind it from its `surface` hook. Smoke, beams and dust fade out where they meet the floor instead of ending in a hard line:

```typescript
const smoke = Scene.material({
  alpha: 'blend',
  reads: { sceneDepth: true },
  surface: GPU.fn([Scene.SurfaceInput], Scene.Surface)`(p: Input) -> Output {
    let fade = smoothstep(0.0, 0.25, distanceBehind(p));
    return Output(vec4f(p.color.rgb, p.color.a * fade), p.normal, p.roughness, p.metalness, p.emissive, p.occlusion);
  }`.$uses({ Input: Scene.SurfaceInput, Output: Scene.Surface, distanceBehind: Scene.distanceBehind }),
})
```

```typescript
Scene.distanceBehind   // (input: SurfaceInput) -> f32, metres to the solid scene along the view, with reads.sceneDepth
Scene.sampleSceneDepth // (uv: vec2f) -> f32, with reads.sceneDepth
Scene.sampleSceneColor // (uv: vec2f) -> vec4f, with reads.sceneColor
```

Turn the same distance around for a shield that glows where it touches something (`1.0 - smoothstep(0.0, 0.1, distanceBehind(p))`), or use it as depth for shoreline foam and murky fog. `sampleSceneColor(p.screen)` is the light behind this pixel, in the units of `Surface.color` on an unlit material, so offsetting its uv bends the picture for heat haze or glass. `sampleSceneDepth` is WebGPU depth, 1 for the sky. Both clamp to the camera's viewport and work in effects too.

`reads` needs `alpha: 'blend'`, `'premultiplied'`, `'add'` or `'multiply'`, or a `transmission` above 0. These materials see solid surfaces only, never each other, and do not write depth. `sort` orders them among the other see-through materials, except that see-through materials which write depth draw after them.

### Shading functions

Pass functions from `Scene.shading` to a TypeGPU hook with `$uses`. Use unit vectors in the same coordinate space. `Scene.SurfaceInput.geometricNormal` is the interpolated world normal before the normal map. Lit materials flip it on back faces. Unlit materials keep the vertex orientation. `normal` includes the map.

| Function | Result |
| --- | --- |
| `curvature(world, normal)` | Root mean square change of the normal per world unit. Call it in uniform control flow in `surface`, where screen derivatives are available. |
| `diffuseProfile(cosine, width)` | RGB cosine response integrated over a parabolic diffusion profile. Widths clamp to 0–1. A zero width gives ordinary clamped cosine. |
| `ggx(normal, view, light, roughness, f0)` | One specular lobe with RGB reflectance at normal incidence and perceptual roughness clamped to 0.04–1. Includes the light cosine. |

For skin, use a longer diffusion distance for red light. Multiply the distances by curvature to soften the transition into shadow around a nose or ear. This local approximation keeps pores in the highlights. It does not blur across cast shadows or trace light through the mesh. A TypeGPU private variable carries each fragment's values from `surface` into its light loop.

```ts
import { GPU, Scene } from 'one/game'
import tgpu from 'typegpu'

const { curvature, diffuseProfile, ggx } = Scene.shading
const geometric = tgpu.privateVar(GPU.vec3f)
const width = tgpu.privateVar(GPU.vec3f)
const detail = tgpu.privateVar(GPU.vec3f)

const surface = GPU.fn([Scene.SurfaceInput], Scene.Surface)`(p: Input) -> Output {
  geometric = p.geometricNormal;
  let radius = vec3f(0.003, 0.00126, 0.00069);
  width = radius * curvature(p.world, geometric);
  detail = radius / (radius + 0.00065);
  return Output(p.color, p.normal, p.roughness, p.metalness, p.emissive, p.occlusion);
}`.$uses({ Input: Scene.SurfaceInput, Output: Scene.Surface, geometric, width, detail, curvature })

const light = GPU.fn([Scene.LightInput], GPU.vec3f)`(p: Light) -> vec3f {
  let n = p.normal;
  let v = p.view;
  let l = p.direction;
  let cosine = mix(vec3f(dot(n, l)), vec3f(dot(geometric, l)), detail);
  let f0 = vec3f(0.02777778);
  let base = (1.0 - f0) * p.albedo * diffuseProfile(cosine, width) / 3.14159265;
  let oil = ggx(n, v, l, max(0.12, p.roughness * 0.72), f0);
  let tissue = ggx(n, v, l, p.roughness * 1.35, f0);
  return (base + mix(tissue, oil, 0.28)) * p.color * p.shadow;
}`.$uses({ Light: Scene.LightInput, geometric, width, detail, diffuseProfile, ggx })

export function skin(colorTexture: number, normalTexture: number) {
  return Scene.material({
    surface, light, colorTexture, normalTexture, normalScale: 0.67, roughness: 0.45, ior: 1.4,
  })
}
```

### Material layers

Clearcoat and transmission follow glTF's `KHR_materials_clearcoat`, `KHR_materials_transmission`, `KHR_materials_ior` and `KHR_materials_volume`, and `Scene.glb` imports them. `clearcoat` adds a dielectric layer with its own `clearcoatRoughness` over the base surface. `transmission` lets light through the surface: the material draws after opaque geometry and refracts what is behind it by `ior` over `thickness` world units, blurs it with roughness, and tints it toward `attenuationColor` once light has travelled `attenuationDistance` (unset means no tint). Transmission is independent of `alpha`, never writes depth (`depthWrite: true` throws), and sees only opaque and masked geometry, not other transparent surfaces. `specular` follows `KHR_materials_specular`'s `specularFactor`: it scales a non-metal's reflectance, which `ior` sets at normal incidence (0.04 at the default 1.5). `environmentIntensity` scales the environment light a material receives, diffuse and specular.

Set `tonemapped: false` for screens, UI and video inside a lit scene. Exposure still applies, so an unlit colour or texture comes out exactly as authored, but tone mapping, grading, bloom, vignette and grain don't. These materials draw after post into a display layer, depth-tested against the scene, which the camera lays over its image. Anything drawn over them must also be `tonemapped: false`, because tone-mapped transparent surfaces sit under the layer. Cameras that write a render target or capture a probe draw them tone-mapped. Transmissive, water and `multiply` materials can't skip tone mapping.

Water materials accept the surface, texture and vertex options of `Scene.material` and use alpha blending. They refract opaque color through the scene depth and sample a `PlanarReflection` when one is present. An optional `liquid(color: vec4f, world: vec3f, normal: vec3f, view: vec3f, time: f32, depth: f32) -> vec4f` hook tints the final water or adds foam. The ocean uses spectral displacement and takes an optional `ocean(world: vec3f, time: f32) -> vec3f` hook that returns swell scale, chop scale and additional height.

Use a proxy mesh for a volumetric material. The `volume(color: vec4f, entry: vec3f, ray: vec3f, time: f32) -> vec4f` hook integrates the local-space ray from the proxy surface and returns linear color and opacity. Volumes default to alpha blending. Set `alpha: 'add'` for emissive light beams.

### Projected decals, detail normals, SSR, and world motion

`Scene.materials.decal` projects a material onto opaque geometry inside a unit box (`Scene.Decal({ material })` or `Scene.Instances({ mesh: Scene.decalMesh(), material })`) by reading opaque scene depth without z-fighting. `angleFade` fades projections on steep surfaces relative to the box `+Y` axis, and `edgeFade` softens the box edges. Decals participate in direct lights, shadows, GI, fog, and bloom.

`detailNormalTexture` blends a tiled high-frequency normal map over the base normal using `detailScale` and `detailStrength`, fading automatically with screen-space derivatives so distant surfaces do not shimmer.

`Scene.ScreenSpaceReflections` attaches to a camera or `Scene.Volume` to layer forward half-resolution screen-space reflections over reflection probes and sky IBL. Surfaces with roughness at or above `maxRoughness` skip raymarching, and rays that leave the screen fall back smoothly to reflection probes and environment light.

`Scene.motion` exports composable TypeGPU helpers for living worlds: `windSway(world, weight, direction, strength, gustiness, time)`, `cloudShadow(world, sunDir, windOffset, coverage, softness)`, `waterCaustics(world, normal, sunDir, time, scale)`, `microGrain(world, normal, scale, strength)`, and `blendDetailNormal(base, detail, strength)`.

## Post-processing and GPU particles

Fixed physical pass order: lighting (AO) → `'opaque'` kernels → custom `'opaque'` effects → fog → transparents → motion blur → depth of field → custom `'hdr'` effects → bloom → exposure → tonemap → grade/LUT → custom `'display'` effects → vignette/grain → AA → present.

```typescript
Scene.AmbientOcclusion({ radius?: number, intensity?: number })
Scene.Exposure({ ev100?: number, auto?: { min: number; max: number; speed?: number }, compensation?: number })
Scene.Bloom({ intensity?: number, threshold?: number, knee?: number, radius?: number })
Scene.Tonemap({ curve?: 'aces' | 'agx' | 'khronos' | 'reinhard' | 'none' })
Scene.ColorGrade({ temperature?: number, tint?: number, saturation?: number, contrast?: number, lift?: Vec3, gamma?: Vec3, gain?: Vec3, lut?: number })
Scene.Vignette({ intensity?: number, smoothness?: number, color?: Vec3 })
Scene.FilmGrain({ intensity?: number, size?: number })
Scene.DepthOfField({ focus: number, aperture: number })
Scene.MotionBlur({ intensity?: number })

Scene.effect({
  stage: 'opaque' | 'hdr' | 'display', reads?: { sceneDepth?: boolean },
  uniforms?: { schema: AnyWgslStruct, value: unknown },
  textures?: readonly TextureBinding[], fragment: TgpuFn,
}, asset?: AssetOptions): number
Scene.Effect({ effect: number, camera?: number, order?: number, weight?: number, params?: Vec4 })
Scene.EffectInput // { color: vec4f, uv: vec2f, texel: vec2f, depth: f32, params: vec4f, time: f32, eye: vec3f, ray: vec3f }
Scene.sampleSceneColor // (uv: vec2f) -> vec4f
Scene.sampleSceneDepth // (uv: vec2f) -> f32, with reads.sceneDepth

Scene.Instances({ mesh: number, material: number, count: number, place: TgpuFn })
Scene.Particles({
  mesh?: number, material: number, maxCount: number,
  rate?: number, burst?: number, lifetime?: number, space?: 'local' | 'world',
  spawn: TgpuFn, step: TgpuFn,
})
```

Ambient occlusion uses opaque depth and a radius in world units. It preserves the fog contribution. Color grading works in linear color after tonemapping. Temperature and tint are centered at zero, saturation and contrast at one, and lift, gamma and gain apply per channel. Use a linear 3D texture for the LUT, with red, green and blue along X, Y and Z. The camera blends the selected LUT from identity by its resolved volume weight. Vignette intensity and smoothness range from zero to one, and film grain size is in backing pixels.

Depth of field uses `focus` as the distance along the camera axis in metres. A larger `aperture` increases foreground and background blur. Set `aperture` to zero for a sharp image. Both settings blend through look volumes and can be overridden on the camera.

Motion blur samples in the direction of camera and opaque model motion. `intensity` is a multiplier on motion between frames. The default is 1 and zero disables the pass. Intensity blends through look volumes and can be overridden on the camera.

Declare the fragment with `GPU.fn([Scene.EffectInput], GPU.vec4f)`. Include the uniform schema as the second argument when supplying `uniforms`. Uniform values belong to the effect asset. Change `Effect.params` for per-entity animation. UVs are local to the camera viewport. `eye` is the camera's world position, and `ray` is the normalized world direction obtained by unprojecting the pixel with the current view projection, including `viewOffset`. Enable `reads.sceneDepth` to receive WebGPU depth in `[0, 1]` with `1` for the sky. Opaque and HDR effects receive scene-light color, and display effects receive display-encoded color after grading. To read neighbouring pixels (outlines, edge detection, blurs), add `Scene.sampleSceneColor` or `Scene.sampleSceneDepth` to the fragment's `$uses` and call them at any uv. `texel` is one pixel's size in uv, so `input.uv + vec2f(input.texel.x, 0.0)` is the pixel to the right. Reads clamp to the camera's viewport and see the scene before this effect. They follow Unity URP's `SampleSceneColor` and `SampleSceneDepth` and Godot's `SCREEN_PIXEL_SIZE`. Sample custom textures with a `Scene.textureSlot` as with a material. Effects run in ascending `order` within each stage. Attach an `Effect` to a `Volume` to multiply its `weight` by that volume's contribution to the camera. HDR render targets skip the display stage.

An `'opaque'` effect changes the light of the opaque scene. It sees the color before fog and before transparents, and what it changes is fogged and covered by transparents like any lit surface, so an effect that adds bounce light to a foggy scene needs no fog code of its own. Kernels with `stage: 'opaque'` have already run, so it can draw what they wrote for this frame.

`Instances.place` takes the zero-based instance index (`u32`) and returns a local transform matrix (`mat4x4f`). The GPU composes it with the entity's `Transform` and uses the same placements for shadows. The instances share the mesh and material in one instanced draw per pass.

Particles use a camera-facing quad when `mesh` is omitted. Add a `Transform` to the emitter entity. `rate` defaults to 20 particles per second, `burst` to zero, and `lifetime` to one second. Use `rate: 0` for a one-shot burst. `maxCount` limits the emitter's GPU slots, and new particles replace the oldest when the emitter reaches capacity. In `'local'` space, particles move with the emitter. In `'world'` space, the emitter transforms their starting position and velocity once at spawn.

Declare a shared TypeGPU struct with `position: vec3f`, `velocity: vec3f`, `size: f32` and `color: vec4f`. `spawn(index: u32, seed: u32)` returns a particle. `step(particle, dt: f32, age: f32)` returns its updated state. `dt` is world time in seconds and `age` is the fraction of the particle's lifetime. Integrate velocity in `step` to move the particle. The GPU advances each emitter once per scene frame, then uses the same state for every camera. `Scene.Particles` spawns an emitter as a compute entity and an `Instances` batch over one particle buffer, so an emitter entity cannot also carry its own `Scene.Compute` or `Scene.Instances`.

## Buffers and compute

Keep your own data on the GPU, rewrite it with compute shaders each frame, and read it from materials and effects. A voxel grid, a bounding volume hierarchy or a grid of light probes is a buffer plus the compute passes that update it.

```typescript
Scene.buffer(schema: AnyWgslData, options: { count: number, data?: ArrayBufferView } & AssetOptions): number
Scene.writeBuffer(buffer: number, data: ArrayBufferView, offset?: number): void
Scene.readBuffer(buffer: number, offset?: number, count?: number): Promise<ArrayBuffer>
Scene.bufferSlot(schema: AnyWgslData, access?: 'read' | 'write'): BufferSlot
type BufferBinding = { slot: BufferSlot; buffer: number }

Scene.compute({
  kernel: TgpuFn,                       // (input: Scene.ComputeInput) => void
  reads?: { sceneDepth?: boolean, sceneColor?: boolean },
  workgroup?: [number, number, number], // default [64, 1, 1]
  buffers?: readonly BufferBinding[],
  textures?: readonly TextureBinding[],
  uniforms?: { schema: AnyWgslStruct, value: unknown },
}, asset?: AssetOptions): number

Scene.texture({ width, height, depth? }, { format: TextureFormat, kind?: '2d' | '3d' })
Scene.textureSlot(kind, { access?: 'read' | 'write', format?: TextureFormat })
type TextureFormat = 'rgba8unorm' | 'rgba16float' | 'r32float' | 'rgba32float' | 'r32uint'

Scene.Compute({
  compute: number,
  count: Vec3,     // invocations along each axis
  order?: number,  // ascending, default 0
  every?: number,  // every nth scene frame, default 1; 0 runs once
  params?: Vec4,
  stage?: 'frame' | 'opaque', // default 'frame'
  camera?: number,            // with stage 'opaque', only this camera
})
Scene.ComputeInput // { id: vec3u, count: vec3u, time: f32, dt: f32, params: vec4f }

Scene.viewCamera     // { viewProjection: mat4x4f, inverseViewProjection: mat4x4f, eye: vec3f, size: vec2f }
Scene.loadSceneDepth // (pixel: vec2u) -> f32, with reads.sceneDepth
Scene.loadSceneColor // (pixel: vec2u) -> vec4f, with reads.sceneColor

Scene.lightCount     // () -> u32
Scene.light          // (index: u32, world: vec3f) -> Scene.LightSample
Scene.LightSample    // { direction: vec3f, color: vec3f, shadow: f32 }

Scene.material({ ..., buffers?: readonly BufferBinding[] })
Scene.effect({ ..., buffers?: readonly BufferBinding[] })
Scene.Instances({ ..., count: number | { buffer: number, offset?: number } })
```

A buffer holds `count` elements of a TypeGPU schema and starts zeroed unless you pass `data`. `writeBuffer` and `readBuffer` take `offset` and `count` in elements. `readBuffer` resolves with a copy of the bytes the GPU held when it ran.

A slot names a buffer inside a shader, as `Scene.textureSlot` does for a texture. Add `slot.data` to a shader function's `$uses` under the name the function indexes, and pair the slot with a buffer asset in `buffers`. One buffer can sit behind several slots: a `'write'` slot in the kernel that fills it and a `'read'` slot in the material that draws from it. Materials and effects only read.

Declare the kernel with `GPU.fn([Scene.ComputeInput])`, adding the uniform schema as a second argument when supplying `uniforms`. It runs once for each `id` below `count`, so a kernel over a 64 by 64 grid uses `count: [64, 64, 1]` and, typically, `workgroup: [8, 8, 1]`. The three workgroup sizes multiply to at most 256. `time` is world time in seconds, `dt` the time since compute entities last ran, and `params` the entity's own four values.

A texture with a `format` is one a kernel can write. Leave `data` out for an empty texture, or pass tightly packed pixels in that format. It is linear, 2D or 3D, and has no mipmaps. A `'write'` slot of the same format lets a kernel call `textureStore`. A read slot of that format, in a kernel, material or effect, reads it back: sample `rgba8unorm` and `rgba16float` as any other texture, and read `r32float`, `rgba32float` and `r32uint` with `textureLoad`, which is also how a `r32uint` texture arrives as `u32`.

Compute entities run once per scene frame, before shadows and cameras, in ascending `order`, unless they set a `stage`. Each runs in its own pass, so a later kernel reads what an earlier one wrote. `Scene.Hidden` skips a compute entity. A material's `vertex`, `surface` and `light` hooks and an `Instances` `place` function can all read the material's buffers, which is how a kernel's output becomes geometry:

Set `stage: 'opaque'` to run a kernel inside the frame of each camera that draws, or of the one in `camera`. It runs after the camera's opaque surfaces and ambient occlusion and before fog and transparents, which is where a screen-space effect or a ray tracer that has to match the scene belongs. Only such a kernel can use `Scene.viewCamera`, `Scene.loadSceneDepth` and `Scene.loadSceneColor`: add them to its `$uses`, and declare what it loads in `reads`. `viewCamera.size` is the camera's region in pixels, and `pixel` counts from that region's top left corner and clamps to it. Depth is WebGPU depth in `[0, 1]`, with `1` for the sky, and color is scene light with the camera's fog taken back out. Write the result to a texture and draw it with an `Effect`:

```typescript
const outline = GPU.fn([Scene.ComputeInput])`(input: ComputeInput) {
  let pixel = input.id.xy;
  if (any(vec2f(pixel) >= viewCamera.size)) { return; }
  let here = loadSceneDepth(pixel);
  let edge = max(abs(here - loadSceneDepth(pixel + vec2u(1, 0))), abs(here - loadSceneDepth(pixel + vec2u(0, 1))));
  textureStore(edges, pixel, vec4f(smoothstep(0.0005, 0.002, edge)));
}`.$uses({
  ComputeInput: Scene.ComputeInput,
  viewCamera: Scene.viewCamera,
  loadSceneDepth: Scene.loadSceneDepth,
  edges: edgesOut.texture,
})
```

`Scene.light` and `Scene.lightCount` give your shader the scene's own lights and shadows, in an effect or a kernel with `stage: 'opaque'`. Loop `index` from 0 to `lightCount()` over the directional, point, spot and area lights that reach the camera's layers. `direction` points toward the light. `color` includes intensity, distance and cone falloff. `shadow` runs from 0 to 1 and comes from the camera's shadow maps, as `Scene.LightInput` holds it in a material's `light` hook, so a point outside the cascades counts as lit. An area light counts as one point at its middle. Multiply `color * shadow` by your surface's response, `albedo / PI * max(dot(normal, direction), 0.0)` for a diffuse one:

```typescript
const bounce = GPU.fn([GPU.vec3f, GPU.vec3f, GPU.vec3f], GPU.vec3f)`(world: vec3f, normal: vec3f, albedo: vec3f) -> vec3f {
  var sum = vec3f(0.0);
  for (var i = 0u; i < lightCount(); i++) {
    let sample = light(i, world);
    sum += sample.color * sample.shadow * max(dot(normal, sample.direction), 0.0);
  }
  return sum * albedo / 3.14159;
}`.$uses({ light: Scene.light, lightCount: Scene.lightCount })
```

Give `Instances` a `count` of `{ buffer, offset }` to let a kernel decide how many instances draw, for the visible faces of a voxel chunk or the survivors of a culling pass. The count is the `u32` at `offset`, counted in 32-bit words from the start of the buffer, as the frame's kernels left it. It reaches the draw without a round trip through JavaScript, so `FrameStats.instances` does not include it.

```typescript
const Cell = GPU.struct({ position: GPU.vec3f, height: GPU.f32 })
const cells = Scene.buffer(Cell, { count: 64 * 64 })
const write = Scene.bufferSlot(Cell, 'write')
const read = Scene.bufferSlot(Cell)

const wave = GPU.fn([Scene.ComputeInput])`(input: ComputeInput) {
  let p = vec2f(input.id.xy);
  let height = 1.5 + sin(p.x * 0.3 + input.time * 2.0) * cos(p.y * 0.3 + input.time);
  cells[input.id.y * 64u + input.id.x] = Cell(vec3f(p.x - 32.0, 0.0, p.y - 32.0), height);
}`.$uses({ ComputeInput: Scene.ComputeInput, Cell, cells: write.data })

world.spawn(Scene.Compute({
  compute: Scene.compute({ kernel: wave, workgroup: [8, 8, 1], buffers: [{ slot: write, buffer: cells }] }),
  count: [64, 64, 1],
}))

const place = GPU.fn([GPU.u32], GPU.mat4x4f)`(index: u32) -> mat4x4f {
  let cell = cells[index];
  return mat4x4f(vec4f(0.8, 0.0, 0.0, 0.0), vec4f(0.0, cell.height, 0.0, 0.0), vec4f(0.0, 0.0, 0.8, 0.0),
    vec4f(cell.position.x, cell.height * 0.5, cell.position.z, 1.0));
}`.$uses({ cells: read.data })

world.spawn(Scene.Transform(), Scene.Instances({
  mesh: Scene.mesh(Scene.geometry.box({})),
  material: Scene.material({ buffers: [{ slot: read, buffer: cells }] }),
  count: 64 * 64,
  place,
}))
```
