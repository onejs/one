import { mountGPUShader } from '../platform/shaderGPU'
import { skinRippleDuration, skinRippleProgram } from '../skin/frameSwap'

export function stageSkinRipple(output: OffscreenCanvasRenderingContext2D) {
  const backdrop: { current: ImageData | null } = { current: null }
  const overlay = new OffscreenCanvas(1, 1)
  const { wgsl, data } = skinRippleProgram()
  let renderer: Awaited<ReturnType<typeof mountGPUShader>> = null
  let outgoing: ImageData | null = null
  let started: number | undefined
  let presented = false
  let reducedMotion = false
  void mountGPUShader(overlay, wgsl, data.byteLength, undefined, backdrop, () => {
    output.globalCompositeOperation = 'source-over'
    output.drawImage(overlay, 0, 0)
  }).then(
    (mounted) => {
      renderer = mounted
      if (mounted)
        void mounted.deviceLost.then(() => {
          renderer = null
          outgoing = null
          mounted.dispose()
        })
    },
    (error: unknown) => console.error('One skin ripple could not start', error),
  )
  return {
    capture() {
      if (!renderer || reducedMotion || !presented) return
      const { width, height } = output.canvas
      if (!width || !height) return
      const snapshot = output.getImageData(0, 0, width, height)
      return () => {
        outgoing = snapshot
        started = undefined
      }
    },
    setReducedMotion(enabled: boolean) {
      reducedMotion = enabled
      if (enabled) outgoing = null
    },
    present(time: number) {
      presented = true
      if (!outgoing || !renderer) return
      const { width, height } = output.canvas
      started ??= time
      const elapsed = time - started
      if (
        elapsed >= skinRippleDuration ||
        width !== outgoing.width ||
        height !== outgoing.height
      ) {
        outgoing = null
        return
      }
      data[0] = width
      data[1] = height
      data[4] = elapsed / 1000
      backdrop.current = outgoing
      renderer.draw(data)
      backdrop.current = null
    },
  }
}
