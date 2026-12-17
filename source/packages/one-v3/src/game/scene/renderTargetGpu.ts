import { markUploaded } from '../assets'
import { renderTargetStore } from './renderTarget'
import type { PostPass, PostStack } from './post'

const shader = /* wgsl */ `
@fragment fn linearOutput(in: Screen) -> @location(0) vec4f {
  let source = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  return vec4f(source.rgb * post.exposure + bloomAt(in.uv), source.a);
}

@fragment fn blit(in: Screen) -> @location(0) vec4f {
  return textureSampleLevel(scene, linearSampler, in.uv, 0.0);
}
`

type Descriptor = NonNullable<ReturnType<typeof renderTargetStore.get>>

export class RenderTargetGpu {
  private readonly targets = new Map<number, ReturnType<RenderTargetGpu['create']>>()
  private readonly pipelines = new Map<GPUTextureFormat, GPURenderPipeline>()

  constructor(
    private readonly device: GPUDevice,
    private readonly post: PostStack,
    private readonly sampleCount: number,
  ) {}

  assets(ids: ReadonlySet<number>, size: readonly [number, number]) {
    const results = []
    const limit = this.device.limits.maxTextureDimension2D
    for (const id of ids) {
      const descriptor = renderTargetStore.get(id)
      if (!descriptor) continue
      const [baseWidth, baseHeight] = descriptor.size ?? size
      const width = Math.min(limit, Math.max(1, Math.round(baseWidth * descriptor.scale)))
      const height = Math.min(
        limit,
        Math.max(1, Math.round(baseHeight * descriptor.scale)),
      )
      let entry = this.targets.get(id)
      if (entry?.width !== width || entry.height !== height) {
        entry?.dispose()
        entry = this.create(width, height, descriptor)
        this.targets.set(id, entry)
        markUploaded(id, entry.bytes)
      }
      results.push({ id, ...entry.native })
    }
    return results
  }

  evict(id: number) {
    this.targets.get(id)?.dispose()
    this.targets.delete(id)
  }

  dispose() {
    for (const entry of this.targets.values()) entry.dispose()
  }

  private create(width: number, height: number, { hdr, depth, mipmaps }: Descriptor) {
    const format = hdr ? this.post.sceneFormat : 'rgba8unorm'
    const sampleFormat = hdr ? this.post.sceneFormat : 'rgba8unorm-srgb'
    const levels = mipmaps ? 1 + Math.floor(Math.log2(Math.max(width, height))) : 1
    const texelBytes = hdr ? (format === 'rg11b10ufloat' ? 4 : 8) : 4
    let composite = this.pipelines.get(format)
    if (!composite) {
      composite = this.post.createPipeline(
        format,
        hdr ? 'linearOutput' : 'composite',
        shader,
      )
      this.pipelines.set(format, composite)
    }
    const backing = this.post.createTargets(width, height, this.sampleCount, composite)
    const output = this.device.createTexture({
      size: [width, height],
      format,
      mipLevelCount: levels,
      viewFormats: hdr ? [] : [sampleFormat],
      usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING,
    })
    const mips: PostPass[] = []
    let bytes = backing.bytes + width * height * texelBytes
    if (levels > 1) {
      const pipeline = this.post.createPipeline(sampleFormat, 'blit', shader, true)
      let input = output.createView({ format: sampleFormat, mipLevelCount: 1 })
      for (let baseMipLevel = 1; baseMipLevel < levels; baseMipLevel++) {
        const target = output.createView({
          format: sampleFormat,
          baseMipLevel,
          mipLevelCount: 1,
        })
        mips.push({ pipeline, bindings: this.post.filterGroup(input), target })
        bytes +=
          Math.max(1, width >> baseMipLevel) *
          Math.max(1, height >> baseMipLevel) *
          texelBytes
        input = target
      }
    }
    return {
      width,
      height,
      bytes,
      native: {
        ...backing.native,
        output: output.createView({ mipLevelCount: 1 }),
        sample: output.createView({ format: sampleFormat }),
        mips,
        depthRetained: depth,
        linear: hdr,
      },
      dispose() {
        backing.dispose()
        output.destroy()
      },
    }
  }
}
