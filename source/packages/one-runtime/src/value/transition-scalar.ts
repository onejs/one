// the standalone browser kernel evaluates its curves without a simulator module.
export const transitionNumberMath = {
  sampledCurve(samples: readonly number[], elapsedMs: number, frameMs: number): number {
    const at = Math.max(0, elapsedMs) / frameMs
    const index = Math.floor(at)
    if (index >= samples.length - 1) return samples[samples.length - 1]!
    return samples[index]! + (samples[index + 1]! - samples[index]!) * (at - index)
  },
  presentationSpring(elapsedMs: number, response: number, damping: number): number {
    if (elapsedMs <= 0) return 0
    if (!Number.isFinite(elapsedMs)) return 1
    const omega = (2 * Math.PI) / response
    const dt = 1 / 300
    let position = 0
    let velocity = 0
    let t = 0
    while (t < elapsedMs / 1000) {
      position += velocity * dt
      velocity += (omega * omega * (1 - position) - 2 * damping * omega * velocity) * dt
      t += dt
    }
    return position
  },
}
