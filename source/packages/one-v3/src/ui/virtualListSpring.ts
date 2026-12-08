import type { Spring } from '../platform/animatorTypes'

const defaultSpring: Spring = { duration: 0.35, bounce: 0 }

const presets = {
  smooth: { duration: 0.5, bounce: 0 },
  snappy: { duration: 0.5, bounce: 0.15 },
  bouncy: { duration: 0.5, bounce: 0.3 },
}

export function virtualListSpring(spring: Spring = defaultSpring) {
  const config = typeof spring === 'string' ? presets[spring] : spring
  if ('stiffness' in config) {
    const mass = config.mass ?? 1
    const damping = config.allowOverDamping
      ? config.damping
      : Math.min(config.damping, 2 * Math.sqrt(config.stiffness * mass))
    return { mass, stiffness: config.stiffness, damping, restMs: undefined }
  }
  const ratio = 'dampingRatio' in config ? config.dampingRatio : 1 - (config.bounce ?? 0)
  const epsilon = 'epsilon' in config ? (config.epsilon ?? 0.001) : 0.001
  const duration =
    'response' in config
      ? undefined
      : 'settlingDuration' in config
        ? config.settlingDuration
        : (config.duration ?? 0.35)
  const decay = -Math.log(epsilon)
  const frequency =
    'response' in config
      ? (2 * Math.PI) / config.response
      : (decay + Math.log1p(decay)) / (duration! * Math.min(ratio, 1 / ratio))
  return {
    mass: 1,
    stiffness: frequency * frequency,
    damping: 2 * ratio * frequency,
    restMs: duration === undefined ? undefined : duration * 1000,
  }
}
