import { markUploaded, onAssetEvict, recordOf, touchAsset } from '../assets'
import { gpuBuffer } from './bufferGpu'
import {
  filterable,
  isExternalImage,
  texelBytes,
  textureDimensions,
  textureGpu,
  textureStore,
  type TextureOptions,
  type TextureWriteSource,
} from './texture'
import type { BlockImage } from './ktx2'
import type { MaterialMap } from './materialTextures'

const colorMip = /* wgsl */ `
struct Quad { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var linearSampler: sampler;
@vertex fn vertex(@builtin(vertex_index) i: u32) -> Quad {
  let uv = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return Quad(vec4f(uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0), 0.0, 1.0), uv);
}
@fragment fn fragment(quad: Quad) -> @location(0) vec4f {
  return textureSampleLevel(source, linearSampler, quad.uv, 0.0);
}`

function volumeMip(srgb: boolean) {
  return /* wgsl */ `
@group(0) @binding(0) var source: texture_3d<f32>;
@group(0) @binding(1) var linearSampler: sampler;
@group(0) @binding(2) var destination: texture_storage_3d<rgba8unorm, write>;
@compute @workgroup_size(4, 4, 4) fn main(@builtin(global_invocation_id) i: vec3u) {
  let size = textureDimensions(destination);
  if (any(i >= size)) { return; }
  let color = textureSampleLevel(source, linearSampler, (vec3f(i) + 0.5) / vec3f(size), 0.0);
  ${
    srgb
      ? `let rgb = select(color.rgb * 12.92, 1.055 * pow(color.rgb, vec3f(1.0 / 2.4)) - 0.055, color.rgb > vec3f(0.0031308));
  textureStore(destination, i, vec4f(rgb, color.a));`
      : 'textureStore(destination, i, color);'
  }
}`
}

type TextureGpu = {
  texture: GPUTexture
  view: GPUTextureView
  sampler: GPUSampler
  bytes: number
  width: number
  height: number
  levels: number
  format: GPUTextureFormat
}

export class TextureUploads {
  private textures = new Map<number, Map<boolean, TextureGpu>>()
  private readonly mips2d: Map<GPUTextureFormat, GPURenderPipeline>
  private readonly mips3d: Map<boolean, GPUComputePipeline>
  private neutral = new Map<string, TextureGpu>()
  private colorMipModule?: GPUShaderModule
  private disposed = false
  private readonly filter: GPUSampler
  private readonly onWrite = (id: number, source: TextureWriteSource) => {
    this.write(id, source)
  }
  private readonly unsubscribe = onAssetEvict(({ id }) => {
    const versions = this.textures.get(id)
    if (!versions) return
    for (const { texture } of versions.values()) texture.destroy()
    this.textures.delete(id)
  })

  constructor(
    private device: GPUDevice,
    private readonly pooled?: TextureUploads,
  ) {
    textureGpu.flush.add(this.onWrite)
    this.mips2d = pooled?.mips2d ?? new Map()
    this.mips3d = pooled?.mips3d ?? new Map()
    if (pooled) {
      this.filter = pooled.filter
      this.colorMipModule = pooled.colorMipModule
      return
    }
    this.filter = device.createSampler({ minFilter: 'linear', magFilter: 'linear' })
    // prewarm 2d mipmap render pipelines asynchronously so the first texture upload does not compile synchronously
    if (typeof device.createRenderPipelineAsync === 'function') {
      const module = (this.colorMipModule = device.createShaderModule({ code: colorMip }))
      for (const format of ['rgba8unorm-srgb', 'rgba8unorm'] as const) {
        void device
          .createRenderPipelineAsync({
            layout: 'auto',
            vertex: { module, entryPoint: 'vertex' },
            fragment: { module, entryPoint: 'fragment', targets: [{ format }] },
          })
          .then((pipeline) => {
            if (!this.disposed && !this.mips2d.has(format))
              this.mips2d.set(format, pipeline)
          })
          .catch(() => {})
      }
    }
  }

  /** what Frame Core binds for a material or effect map; undefined while its asset is gone */
  bind(map: MaterialMap, requestTarget: (id: number) => void) {
    if (map.kind === 'buffer') {
      const buffer = gpuBuffer(this.device, map.id)
      return buffer && { buffer }
    }
    const target = recordOf(map.id)?.kind === 'renderTarget' ? map.id : 0
    if (target) requestTarget(target)
    const { view, sampler } = this.get(map, target !== 0)
    return { view, sampler, target }
  }

  get(
    { id, kind, srgb, normal, slot }: Exclude<MaterialMap, { kind: 'buffer' }>,
    target = false,
  ): TextureGpu {
    if (target && kind !== '2d') throw new Error('Scene.renderTarget is a 2d texture')
    const asset = target ? undefined : textureStore.resolve(id)
    if (!asset) {
      const format = slot?.format
      const key = target || format ? `${kind}/${format}` : normal ? 'normal' : kind
      const ready = this.neutral.get(key)
      if (ready) return ready
      const depth = kind === 'cube' ? 6 : 1
      const neutral = new Uint8Array(depth * 4).fill(255)
      if (target) neutral.fill(0, 0, 3)
      if (normal) neutral[0] = neutral[1] = 128
      const gpu = this.upload(
        { width: 1, height: 1, data: format ? undefined : neutral, depth },
        { kind, mipmaps: false, format },
        false,
      )
      this.neutral.set(key, gpu)
      return gpu
    }
    const { source, options } = asset.value
    if ((options.kind ?? '2d') !== kind)
      throw new Error(`Scene.material needs a ${kind} texture`)
    if (slot?.format ? slot.format !== options.format : !filterable(options.format))
      throw new Error(
        `a ${options.format} texture needs a Scene.textureSlot of that format`,
      )
    const color = options.colorSpace === undefined ? srgb : options.colorSpace === 'srgb'
    // perf: a device keeps budgeted images until eviction, saving a 14 MiB
    // upload between phone preview views. writable storage belongs to one view.
    const textures =
      asset.record.pool && !options.format && this.pooled
        ? this.pooled.textures
        : this.textures
    let versions = textures.get(asset.id)
    if (!versions) textures.set(asset.id, (versions = new Map()))
    let gpu = versions.get(color)
    if (!gpu) {
      gpu = this.upload(source, options, color)
      versions.set(color, gpu)
      let bytes = 0
      for (const version of versions.values()) bytes += version.bytes
      markUploaded(asset.id, bytes)
    }
    return gpu
  }

  private write(id: number, source: TextureWriteSource) {
    if (this.disposed) return
    const versions = this.textures.get(id)
    if (!versions) return
    const asset = textureStore.get(id)
    if (!asset) return
    const { width, height } = textureDimensions(source)
    const external = isExternalImage(source)
    const texel = texelBytes[asset.options.format ?? 'rgba8unorm']
    const size = { width, height, depthOrArrayLayers: 1 }
    let resized = false
    for (const [srgb, entry] of versions) {
      if (entry.width === width && entry.height === height) {
        if (external) {
          this.device.queue.copyExternalImageToTexture(
            { source },
            { texture: entry.texture },
            size,
          )
        } else {
          this.device.queue.writeTexture(
            { texture: entry.texture },
            source.data,
            { bytesPerRow: width * texel, rowsPerImage: height },
            size,
          )
        }
        if (entry.levels > 1) {
          const commands = this.device.createCommandEncoder()
          for (let mip = 1; mip < entry.levels; mip++) {
            this.colorMip(commands, entry.texture, mip, 0, entry.format)
          }
          this.device.queue.submit([commands.finish()])
        }
      } else {
        entry.texture.destroy()
        versions.set(srgb, this.upload(source, asset.options, srgb))
        resized = true
      }
    }
    if (resized) {
      let bytes = 0
      for (const version of versions.values()) bytes += version.bytes
      markUploaded(id, bytes)
      touchAsset(id)
    }
  }

  private upload(
    source: NonNullable<ReturnType<typeof textureStore.get>>['source'],
    options: NonNullable<ReturnType<typeof textureStore.get>>['options'],
    srgb: boolean,
  ): TextureGpu {
    if ('levels' in source) return this.uploadBlocks(source, options, srgb)
    const { width, height } = textureDimensions(source)
    const dimension = options.kind === '3d' ? '3d' : '2d'
    const external = isExternalImage(source)
    const depth = external ? 1 : (source.depth ?? 1)
    const limit =
      dimension === '3d'
        ? this.device.limits.maxTextureDimension3D
        : this.device.limits.maxTextureDimension2D
    const extent = Math.max(width, height, dimension === '3d' ? depth : 1)
    if (extent > limit)
      throw new RangeError(
        `Scene.texture exceeds the device's ${dimension} texture limit`,
      )
    const levels =
      !options.format && (options.mipmaps ?? dimension === '2d')
        ? 1 + Math.floor(Math.log2(extent))
        : 1
    const format = options.format ?? (srgb ? 'rgba8unorm-srgb' : 'rgba8unorm')
    const texel = texelBytes[options.format ?? 'rgba8unorm']
    const size = { width, height, depthOrArrayLayers: depth }
    const texture = this.device.createTexture({
      size,
      dimension,
      format: dimension === '3d' && !options.format ? 'rgba8unorm' : format,
      viewFormats: dimension === '3d' && srgb && !options.format ? [format] : [],
      mipLevelCount: levels,
      usage:
        GPUTextureUsage.COPY_DST |
        GPUTextureUsage.TEXTURE_BINDING |
        (options.format || (dimension === '3d' && levels > 1)
          ? GPUTextureUsage.STORAGE_BINDING
          : 0) |
        (dimension === '2d' && options.format !== 'r32uint'
          ? GPUTextureUsage.RENDER_ATTACHMENT
          : 0),
    })
    if (!external) {
      if (source.data)
        this.device.queue.writeTexture(
          { texture },
          source.data,
          { bytesPerRow: width * texel, rowsPerImage: height },
          size,
        )
    } else {
      this.device.queue.copyExternalImageToTexture({ source }, { texture }, size)
    }
    let bytes = width * height * depth * texel
    if (levels > 1) {
      const commands = this.device.createCommandEncoder()
      for (let mip = 1; mip < levels; mip++) {
        const w = Math.max(1, width >> mip),
          h = Math.max(1, height >> mip)
        if (dimension === '3d') {
          const z = Math.max(1, depth >> mip)
          this.volumeMip(commands, texture, mip, w, h, z, srgb)
          bytes += w * h * z * 4
        } else {
          for (let layer = 0; layer < depth; layer++)
            this.colorMip(commands, texture, mip, layer, format)
          bytes += w * h * depth * 4
        }
      }
      this.device.queue.submit([commands.finish()])
    }
    const view = texture.createView({
      dimension: options.kind ?? '2d',
      format,
      // a texture with a format keeps its storage usage so a kernel can write this view
      ...(!options.format && { usage: GPUTextureUsage.TEXTURE_BINDING }),
    })
    return {
      texture,
      view,
      sampler: this.sampler(options, dimension === '2d' && levels > 1),
      bytes,
      width,
      height,
      levels,
      format,
    }
  }

  private uploadBlocks(
    { width, height, depth, blocks, levels }: BlockImage,
    { kind = '2d', mipmaps = true, format: stored, sampler }: TextureOptions,
    srgb: boolean,
  ): TextureGpu {
    if (stored || kind === '3d')
      throw new TypeError('a KTX2 texture is 2d or cube and takes no format')
    const format = `${blocks}-unorm${srgb ? '-srgb' : ''}` as const
    const used = mipmaps ? levels : levels.slice(0, 1)
    const texture = this.device.createTexture({
      size: { width, height, depthOrArrayLayers: depth },
      format,
      mipLevelCount: used.length,
      usage: GPUTextureUsage.COPY_DST | GPUTextureUsage.TEXTURE_BINDING,
    })
    let bytes = 0
    used.forEach((data, mipLevel) => {
      // the smallest levels still take whole blocks
      const across = Math.ceil((width >> mipLevel || 1) / 4)
      const down = Math.ceil((height >> mipLevel || 1) / 4)
      this.device.queue.writeTexture(
        { texture, mipLevel },
        data,
        { bytesPerRow: across * 16, rowsPerImage: down },
        { width: across * 4, height: down * 4, depthOrArrayLayers: depth },
      )
      bytes += data.byteLength
    })
    const view = texture.createView({ dimension: kind })
    return {
      texture,
      view,
      sampler: this.sampler({ sampler }, used.length > 1),
      bytes,
      width,
      height,
      levels: used.length,
      format,
    }
  }

  private sampler(options: TextureOptions, mipmapped: boolean) {
    const minFilter = options.sampler?.minFilter ?? 'linear'
    const magFilter = options.sampler?.magFilter ?? 'linear'
    const mipmapFilter = options.sampler?.mipmapFilter ?? 'linear'
    const canAniso =
      mipmapped &&
      minFilter === 'linear' &&
      magFilter === 'linear' &&
      mipmapFilter === 'linear'
    return this.device.createSampler({
      minFilter,
      magFilter,
      mipmapFilter,
      ...options.sampler,
      // webgpu requires all three filters to be linear when maxAnisotropy > 1
      maxAnisotropy: canAniso ? 8 : 1,
    })
  }

  private colorMip(
    commands: GPUCommandEncoder,
    texture: GPUTexture,
    mip: number,
    layer: number,
    format: GPUTextureFormat,
  ) {
    let pipeline = this.mips2d.get(format)
    if (!pipeline) {
      const module = (this.colorMipModule ??= this.device.createShaderModule({
        code: colorMip,
      }))
      pipeline = this.device.createRenderPipeline({
        layout: 'auto',
        vertex: { module, entryPoint: 'vertex' },
        fragment: { module, entryPoint: 'fragment', targets: [{ format }] },
      })
      this.mips2d.set(format, pipeline)
    }
    const layerView = {
      dimension: '2d',
      baseArrayLayer: layer,
      arrayLayerCount: 1,
      mipLevelCount: 1,
    } satisfies GPUTextureViewDescriptor
    const source = texture.createView({ ...layerView, baseMipLevel: mip - 1 })
    const view = texture.createView({ ...layerView, baseMipLevel: mip })
    const pass = commands.beginRenderPass({
      colorAttachments: [{ view, loadOp: 'clear', storeOp: 'store' }],
    })
    pass.setPipeline(pipeline)
    pass.setBindGroup(
      0,
      this.device.createBindGroup({
        layout: pipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: source },
          { binding: 1, resource: this.filter },
        ],
      }),
    )
    pass.draw(3)
    pass.end()
  }

  private volumeMip(
    commands: GPUCommandEncoder,
    texture: GPUTexture,
    mip: number,
    width: number,
    height: number,
    depth: number,
    srgb: boolean,
  ) {
    let pipeline = this.mips3d.get(srgb)
    if (!pipeline) {
      pipeline = this.device.createComputePipeline({
        layout: 'auto',
        compute: {
          module: this.device.createShaderModule({ code: volumeMip(srgb) }),
          entryPoint: 'main',
        },
      })
      this.mips3d.set(srgb, pipeline)
    }
    const source = texture.createView({
      baseMipLevel: mip - 1,
      mipLevelCount: 1,
      format: srgb ? 'rgba8unorm-srgb' : 'rgba8unorm',
      usage: GPUTextureUsage.TEXTURE_BINDING,
    })
    const destination = texture.createView({ baseMipLevel: mip, mipLevelCount: 1 })
    const pass = commands.beginComputePass()
    pass.setPipeline(pipeline)
    pass.setBindGroup(
      0,
      this.device.createBindGroup({
        layout: pipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: source },
          { binding: 1, resource: this.filter },
          { binding: 2, resource: destination },
        ],
      }),
    )
    pass.dispatchWorkgroups(
      Math.ceil(width / 4),
      Math.ceil(height / 4),
      Math.ceil(depth / 4),
    )
    pass.end()
  }

  dispose() {
    this.disposed = true
    textureGpu.flush.delete(this.onWrite)
    this.unsubscribe()
    for (const versions of this.textures.values())
      for (const { texture } of versions.values()) texture.destroy()
    for (const { texture } of this.neutral.values()) texture.destroy()
  }
}
