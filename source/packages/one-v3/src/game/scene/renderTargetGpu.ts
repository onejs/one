import { markUploaded } from '../assets'
import { dataTarget } from './cameraMaterial'
import { renderTargetStore } from './renderTarget'
import { texelBytes } from './texture'
import type { World } from '../world'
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
  private readonly retired: ReturnType<RenderTargetGpu['create']>[] = []
  private readonly pipelines = new Map<string, GPURenderPipeline>()

  constructor(
    private readonly device: GPUDevice,
    private readonly post: PostStack,
    private readonly sampleCount: number,
    private readonly world: World,
  ) {}

  view(id: number) {
    return this.targets.get(id)?.native.sample
  }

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
      const data = dataTarget(this.world, id)
      if (
        entry?.width !== width ||
        entry.height !== height ||
        entry.native.data !== data
      ) {
        const next = this.create(width, height, descriptor, data)
        if (entry) this.retired.push(entry)
        entry = next
        this.targets.set(id, entry)
        markUploaded(id, entry.bytes)
      }
      results.push({ id, ...entry.native })
    }
    return results
  }

  evict(id: number) {
    const entry = this.targets.get(id)
    if (entry) this.retired.push(entry)
    this.targets.delete(id)
  }

  releaseRetired() {
    for (const entry of this.retired) entry.dispose()
    this.retired.length = 0
  }

  dispose() {
    this.releaseRetired()
    for (const entry of this.targets.values()) entry.dispose()
  }

  private create(
    width: number,
    height: number,
    { hdr, depth, mipmaps, format: chosen }: Descriptor,
    data: boolean,
  ) {
    if (chosen === 'r32uint' && !data)
      throw new Error(
        'an r32uint Scene.renderTarget holds what a camera with its own material writes',
      )
    // a chosen format keeps scene light, as hdr does
    const linear = hdr || chosen !== undefined
    const format = chosen ?? (hdr ? this.post.sceneFormat : 'rgba8unorm')
    const sampleFormat = chosen ?? (hdr ? this.post.sceneFormat : 'rgba8unorm-srgb')
    const levels = mipmaps ? 1 + Math.floor(Math.log2(Math.max(width, height))) : 1
    const texel = chosen ? texelBytes[chosen] : hdr && format !== 'rg11b10ufloat' ? 8 : 4
    const key = `${format}/${linear}`
    let composite = this.pipelines.get(key)
    if (!composite && !data) {
      composite = this.post.createPipeline(
        format,
        linear ? 'linearOutput' : 'composite',
        shader,
      )
      this.pipelines.set(key, composite)
    }
    const output = this.device.createTexture({
      size: [width, height],
      format,
      mipLevelCount: levels,
      viewFormats: linear ? [] : [sampleFormat],
      usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING,
    })
    const backing = data
      ? this.dataBacking(output)
      : this.post.createTargets(width, height, this.sampleCount, composite)
    const mips: PostPass[] = []
    let bytes = backing.bytes + width * height * texel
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
          Math.max(1, width >> baseMipLevel) * Math.max(1, height >> baseMipLevel) * texel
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
        linear,
        data,
      },
      dispose() {
        backing.dispose()
        output.destroy()
      },
    }
  }

  // a material writes straight into the target, so there is only a depth buffer beside it
  private dataBacking(output: GPUTexture) {
    const depth = this.device.createTexture({
      size: [output.width, output.height],
      format: 'depth32float',
      usage: GPUTextureUsage.RENDER_ATTACHMENT,
    })
    return {
      native: {
        color: output.createView({ mipLevelCount: 1 }),
        depth: depth.createView(),
        scene: undefined,
        hdr: output,
        transientColor: false,
        bloom: undefined,
      },
      bytes: 4 * output.width * output.height,
      dispose: () => depth.destroy(),
    }
  }
}
