import { mountGPUShader } from '../platform/shaderGPU'
import type { ShaderRasterMount } from '../platform/ShaderSurface'
import type { PeachResource } from '@one/runtime/web/coreContract'

export function stageShaders(
  frame: (
    resource: PeachResource,
    width: number,
    height: number,
    pixels: Uint8Array,
  ) => void,
): ShaderRasterMount {
  return (element, wgsl, size, signal) => {
    const canvas = new OffscreenCanvas(1, 1)
    const raster = new OffscreenCanvas(1, 1)
    const pixels = raster.getContext('2d', { willReadFrequently: true })
    if (!pixels) throw new Error('the stage shader has no 2d context')
    return mountGPUShader(canvas, wgsl, size, signal, undefined, () => {
      if (
        !('resource' in element) ||
        typeof element.resource !== 'number' ||
        !element.resource
      )
        return
      const { width, height } = canvas
      if (raster.width !== width) raster.width = width
      if (raster.height !== height) raster.height = height
      pixels.globalCompositeOperation = 'copy'
      pixels.drawImage(canvas, 0, 0)
      frame(
        element.resource,
        width,
        height,
        new Uint8Array(pixels.getImageData(0, 0, width, height).data.buffer),
      )
    })
  }
}
