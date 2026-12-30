import type {
  PeachCore,
  PeachNode,
  PeachResource,
  PeachSurface,
} from '@one/runtime/web/coreContract'
import type { closurePainter } from '@one/runtime/web/wasm-core'

export const canvasRasterScheme = 'one-canvas:'

export function stageGPUCanvases(
  core: Pick<PeachCore, 'begin' | 'resourceCreate' | 'resourceRelease'> &
    Pick<ReturnType<typeof closurePainter>, 'imagePixels'>,
  surface: PeachSurface,
) {
  const pending = new Set<() => void>()
  const resets = new WeakMap<GPUCanvasContext, () => void>()
  return {
    gpuCanvas(node: PeachNode, canvas: object): GPUCanvasContext | null {
      if (!(canvas instanceof HTMLCanvasElement) || !navigator.gpu) return null
      const output = new OffscreenCanvas(canvas.width, canvas.height)
      const context = output.getContext('webgpu')
      const raster = new OffscreenCanvas(canvas.width, canvas.height)
      const pixels = raster.getContext('2d', { willReadFrequently: true })
      if (!context || !pixels) return null
      let resource: PeachResource | undefined
      const present = () => {
        const { width, height } = output
        if (!canvas.isConnected || width !== canvas.width || height !== canvas.height)
          return
        if (!resource) {
          resource = core.resourceCreate(canvasRasterScheme + node)
          const transaction = core.begin(surface)
          transaction.setImage(node, resource)
          transaction.commit()
        }
        if (raster.width !== width) raster.width = width
        if (raster.height !== height) raster.height = height
        pixels.globalCompositeOperation = 'copy'
        pixels.drawImage(output, 0, 0)
        core.imagePixels(
          resource,
          width,
          height,
          new Uint8Array(pixels.getImageData(0, 0, width, height).data.buffer),
        )
      }
      const reset = () => {
        pending.delete(present)
        const released = resource
        if (!released) return
        resource = undefined
        pending.add(() => {
          if (canvas.isConnected) {
            const transaction = core.begin(surface)
            transaction.setImage(node, 0)
            transaction.commit()
          }
          core.resourceRelease(released)
        })
      }
      const gpu: GPUCanvasContext = {
        __brand: 'GPUCanvasContext',
        canvas,
        configure(config) {
          reset()
          return context.configure(config)
        },
        unconfigure() {
          reset()
          return context.unconfigure()
        },
        getConfiguration: () => context.getConfiguration(),
        getPreferredFormat: () => navigator.gpu.getPreferredCanvasFormat(),
        getCurrentTexture() {
          if (output.width !== canvas.width) output.width = canvas.width
          if (output.height !== canvas.height) output.height = canvas.height
          const texture = context.getCurrentTexture()
          if (texture.width && texture.height) pending.add(present)
          return texture
        },
      }
      resets.set(gpu, reset)
      return gpu
    },
    resetGPUCanvas(context: GPUCanvasContext) {
      resets.get(context)?.()
    },
    releaseGPUCanvas(context: GPUCanvasContext) {
      context.unconfigure()
    },
    presentGPUCanvases() {
      for (const present of pending) present()
      pending.clear()
    },
  }
}
