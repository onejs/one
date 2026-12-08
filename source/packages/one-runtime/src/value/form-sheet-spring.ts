// original ios 27 root sheet ca arguments, mass 1: normal is critical and
// fast is underdamped. presentation has separately supplied parameters.
export const FORM_SHEET_SETTLE_STIFFNESS = 333.3333332805039
export const FORM_SHEET_SETTLE_DAMPING = 36.51483716411749
export const FORM_SHEET_SETTLE_FAST_DAMPING = 29.21186973129399
// below a twentieth of a point the tail is under a sixth of a 3x pixel.
export const FORM_SHEET_SETTLE_REST_DISTANCE = 0.05
// three points a second is a twentieth of a point per 60hz frame.
export const FORM_SHEET_SETTLE_REST_SPEED = 3

// the browser kernel also runs independently of the simulator's native module.
export function sampleWebFormSheetSpring(
  offset: number,
  velocity: number,
  elapsedMs: number,
  stiffness: number,
  damping: number,
): number {
  const omega = Math.sqrt(stiffness)
  const zeta = damping / (2 * omega)
  const t = Math.max(0, elapsedMs) / 1000
  if (zeta === 1) {
    const envelope = Math.exp(-omega * t)
    const slope = velocity + omega * offset
    return envelope * (offset + slope * t)
  }
  if (zeta < 1) {
    const decay = zeta * omega
    const frequency = omega * Math.sqrt(1 - zeta * zeta)
    const sine = Math.sin(frequency * t)
    const cosine = Math.cos(frequency * t)
    const amplitude = (velocity + decay * offset) / frequency
    const envelope = Math.exp(-decay * t)
    return envelope * (offset * cosine + amplitude * sine)
  }
  const spread = Math.sqrt(zeta * zeta - 1)
  const slow = -omega * (zeta - spread)
  const fast = -omega * (zeta + spread)
  const slowAmplitude = (velocity - fast * offset) / (slow - fast)
  const slowPart = slowAmplitude * Math.exp(slow * t)
  const fastPart = (offset - slowAmplitude) * Math.exp(fast * t)
  return slowPart + fastPart
}
