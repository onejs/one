/// <reference types="@webgpu/types" />
import { gpuDevice } from './gpuDevice'
import type { ShaderRenderer } from './ShaderSurface'

type CachedPipeline = {
  bindingLayout: GPUBindGroupLayout
  pipeline: GPURenderPipeline
}

const pipelineCache = new WeakMap<GPUDevice, Map<string, Promise<CachedPipeline>>>()

function gpuPipeline(
  device: GPUDevice,
  wgsl: string,
  size: number,
  format: GPUTextureFormat,
  hasBackdrop: boolean,
): Promise<CachedPipeline> {
  let cache = pipelineCache.get(device)
  if (!cache) {
    cache = new Map()
    pipelineCache.set(device, cache)
  }
  const key = `${format}:${hasBackdrop ? 1 : 0}:${size}:${wgsl}`
  const existing = cache.get(key)
  if (existing) return existing
  const entries: GPUBindGroupLayoutEntry[] = [
    {
      binding: 0,
      visibility: GPUShaderStage.FRAGMENT,
      buffer: { type: 'uniform', minBindingSize: size },
    },
  ]
  if (hasBackdrop)
    entries.push({
      binding: 1,
      visibility: GPUShaderStage.FRAGMENT,
      texture: { sampleType: 'unfilterable-float' },
    })
  const bindingLayout = device.createBindGroupLayout({ entries })
  const module = device.createShaderModule({ code: wgsl })
  const pending = device
    .createRenderPipelineAsync({
      layout: device.createPipelineLayout({ bindGroupLayouts: [bindingLayout] }),
      vertex: { module, entryPoint: 'oneVertex' },
      fragment: { module, entryPoint: 'oneFragment', targets: [{ format }] },
    })
    .then((pipeline) => ({ bindingLayout, pipeline }))
    .catch((error) => {
      cache.delete(key)
      throw error
    })
  cache.set(key, pending)
  return pending
}

export async function mountGPUShader(
  element: HTMLCanvasElement | OffscreenCanvas,
  wgsl: string,
  size: number,
  signal: AbortSignal | undefined,
  backdrop?: { readonly current: HTMLCanvasElement | ImageData | null },
  present?: () => void,
): Promise<(ShaderRenderer & { deviceLost: GPUDevice['lost'] }) | null> {
  const gpu = globalThis.navigator.gpu
  if (!gpu) return null
  const device = await gpuDevice(gpu)
  if (!device || signal?.aborted) return null
  const context = element.getContext('webgpu')
  if (!context) return null
  const format = gpu.getPreferredCanvasFormat()
  const { bindingLayout, pipeline } = await gpuPipeline(
    device,
    wgsl,
    size,
    format,
    Boolean(backdrop),
  )
  if (signal?.aborted) return null
  const uniforms = device.createBuffer({
    size,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  })
  const bindings: GPUBindGroupEntry[] = [{ binding: 0, resource: { buffer: uniforms } }]
  let bindGroup = backdrop
    ? undefined
    : device.createBindGroup({ layout: bindingLayout, entries: bindings })
  let texture: GPUTexture | undefined
  let lastImage: WeakRef<ImageData> | undefined
  let configured = false

  return {
    deviceLost: device.lost,
    draw(data) {
      const width = data[0]
      const height = data[1]
      const source = backdrop?.current
      if (backdrop && (!source || !source.width || !source.height)) return
      if (source) {
        if (texture?.width !== source.width || texture.height !== source.height) {
          texture?.destroy()
          texture = device.createTexture({
            size: [source.width, source.height],
            format: 'rgba8unorm',
            usage:
              GPUTextureUsage.TEXTURE_BINDING |
              GPUTextureUsage.COPY_DST |
              GPUTextureUsage.RENDER_ATTACHMENT,
          })
          bindings[1] = { binding: 1, resource: texture.createView() }
          bindGroup = device.createBindGroup({
            layout: bindingLayout,
            entries: bindings,
          })
        }
        if (texture && source !== lastImage?.deref()) {
          device.queue.copyExternalImageToTexture(
            { source },
            { texture, premultipliedAlpha: true },
            [source.width, source.height],
          )
          lastImage = source instanceof ImageData ? new WeakRef(source) : undefined
        }
      }
      if (!bindGroup) return
      if (element.width !== width) element.width = width
      if (element.height !== height) element.height = height
      if (!configured) {
        context.configure({ device, format, alphaMode: 'premultiplied' })
        configured = true
      }
      device.queue.writeBuffer(uniforms, 0, data)
      const commands = device.createCommandEncoder()
      const pass = commands.beginRenderPass({
        colorAttachments: [
          {
            view: context.getCurrentTexture().createView(),
            loadOp: 'clear',
            storeOp: 'store',
            clearValue: [0, 0, 0, 0],
          },
        ],
      })
      pass.setPipeline(pipeline)
      pass.setBindGroup(0, bindGroup)
      pass.draw(3)
      pass.end()
      device.queue.submit([commands.finish()])
      present?.()
    },
    dispose() {
      if (configured) context.unconfigure()
      texture?.destroy()
      uniforms.destroy()
    },
  }
}
