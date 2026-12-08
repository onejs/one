import { shaderProgram } from '../platform/shaderContract'
import { mountGPUShader } from '../platform/shaderGPU'
import type { ShaderProps } from '../platform/ShaderSurface'

export type StageScreenEffect = Pick<ShaderProps, 'source' | 'uniforms'>

export async function mountScreenEffect(
  output: OffscreenCanvasRenderingContext2D,
  effect: StageScreenEffect,
) {
  const backdrop: { current: ImageData | null } = { current: null }
  const shaded = new OffscreenCanvas(1, 1)
  const { wgsl, data, sample } = shaderProgram(effect.source, effect.uniforms, 'backdrop')
  const renderer = await mountGPUShader(
    shaded,
    wgsl,
    data.byteLength,
    undefined,
    backdrop,
    () => {
      output.globalCompositeOperation = 'copy'
      output.drawImage(shaded, 0, 0)
    },
  )
  if (!renderer) return
  let active = true
  void renderer.deviceLost.then(() => {
    active = false
    renderer.dispose()
  })
  let start: number | undefined
  return (image: ImageData, time: number, x: number, y: number) => {
    if (!active) return false
    const { width, height } = image
    start ??= time
    data[0] = width
    data[1] = height
    data[2] = x
    data[3] = y
    data[4] = (time - start) / 1000
    sample()
    backdrop.current = image
    renderer.draw(data)
    backdrop.current = null
    return true
  }
}
