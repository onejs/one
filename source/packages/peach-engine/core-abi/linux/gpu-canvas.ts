import type { PeachNode } from '@one/runtime/web/coreContract'

type HostCall = (...args: unknown[]) => unknown

export class LinuxGPUCanvas implements GPUCanvasContext {
  readonly __brand = 'GPUCanvasContext'

  private config: GPUCanvasConfigurationOut | null = null
  private current: GPUTexture | undefined
  private pending: GPUTexture | undefined
  private staging: GPUBuffer | undefined
  private mapping = false
  private version = 0

  constructor(
    readonly canvas: HTMLCanvasElement,
    private node: PeachNode,
    private hostCall: HostCall,
  ) {}

  configure(config: GPUCanvasConfiguration) {
    if (
      (config.format !== 'bgra8unorm' && config.format !== 'rgba8unorm') ||
      (config.colorSpace && config.colorSpace !== 'srgb') ||
      (config.toneMapping?.mode && config.toneMapping.mode !== 'standard')
    )
      throw new DOMException(
        'Unsupported WebGPU canvas color format',
        'NotSupportedError',
      )
    this.reset()
    this.staging?.destroy()
    this.staging = undefined
    this.config = {
      device: config.device,
      format: config.format,
      viewFormats: Array.from(config.viewFormats ?? []),
      usage: config.usage ?? GPUTextureUsage.RENDER_ATTACHMENT,
      colorSpace: 'srgb',
      alphaMode: config.alphaMode ?? 'opaque',
      compositingAlphaMode: config.alphaMode ?? 'opaque',
      size: [this.canvas.width, this.canvas.height],
    }
    return undefined
  }

  getPreferredFormat(): GPUTextureFormat {
    return this.config?.format ?? 'bgra8unorm'
  }

  getConfiguration() {
    return this.config && { ...this.config, viewFormats: [...this.config.viewFormats] }
  }

  getCurrentTexture() {
    const config = this.config
    if (!config) throw new DOMException('Canvas is not configured', 'InvalidStateError')
    if (this.current) return this.current
    this.current = config.device.createTexture({
      size: [this.canvas.width, this.canvas.height],
      format: config.format,
      viewFormats: config.viewFormats,
      usage: config.usage | GPUTextureUsage.COPY_SRC,
    })
    const texture = this.current
    queueMicrotask(() => {
      if (this.current !== texture) return
      this.current = undefined
      // keep the latest draw while the previous frame maps, even if drawing stops here.
      this.pending?.destroy()
      this.pending = texture
      this.presentPending()
    })
    return this.current
  }

  reset() {
    this.version++
    this.current?.destroy()
    this.current = undefined
    this.pending?.destroy()
    this.pending = undefined
    this.hostCall('resetGPUCanvas', this.node)
  }

  unconfigure() {
    this.reset()
    this.config = null
    this.staging?.destroy()
    this.staging = undefined
    return undefined
  }

  private presentPending() {
    if (this.mapping || !this.pending || !this.config) return
    const texture = this.pending
    this.pending = undefined
    void this.present(texture, this.config).catch((error: unknown) =>
      console.error(error),
    )
  }

  private async present(texture: GPUTexture, config: GPUCanvasConfigurationOut) {
    try {
      if (!texture.width || !texture.height) return
      const { device } = config
      const { width, height } = texture
      const stride = Math.ceil((width * 4) / 256) * 256
      const size = stride * height
      if (!this.staging || this.staging.size !== size) {
        this.staging?.destroy()
        this.staging = device.createBuffer({
          size,
          usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ,
        })
      }
      const staging = this.staging
      const encoder = device.createCommandEncoder()
      encoder.copyTextureToBuffer(
        { texture },
        { buffer: staging, bytesPerRow: stride, rowsPerImage: height },
        [width, height],
      )
      device.queue.submit([encoder.finish()])
      const version = this.version
      this.mapping = true
      try {
        await staging.mapAsync(GPUMapMode.READ)
        if (version === this.version)
          this.hostCall(
            'gpuCanvasFrame',
            this.node,
            width,
            height,
            stride,
            new Uint8Array(staging.getMappedRange()),
            config.format === 'bgra8unorm',
            config.alphaMode === 'opaque',
          )
      } catch (error: unknown) {
        if (version === this.version) throw error
      } finally {
        if (staging.mapState === 'mapped') staging.unmap()
        this.mapping = false
      }
    } finally {
      texture.destroy()
      this.presentPending()
    }
  }
}
