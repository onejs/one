import { shaderProgram } from '../platform/shaderContract'
import type { Skin } from './types'

export const skinRippleDuration = 420
const rippleSource = `
fn shade(uv: vec2f) -> vec4f {
  let progress = clamp(uniforms.time / ${skinRippleDuration / 1000}, 0.0, 1.0);
  let aspect = uniforms.resolution / max(uniforms.resolution.x, uniforms.resolution.y);
  let offset = uv - vec2f(0.5);
  let distance = length(offset * aspect);
  let edge = mix(-0.06, 0.5 * length(aspect) + 0.06, progress);
  let front = distance - edge;
  let ripple = sin(front * 95.0) * exp(-abs(front) * 45.0) * 0.04;
  let old = sample_backdrop(uv + offset * ripple);
  return vec4f(old.rgb, old.a * smoothstep(-0.025, 0.035, front));
}`

export function skinRippleProgram() {
  return shaderProgram(rippleSource, undefined, 'backdrop')
}

type Capture = (element: HTMLStyleElement | null) => (() => void) | undefined
type ShaderPrewarm = (wgsl: string, byteLength: number, backdrop: boolean) => void
const frameCapture = Symbol.for('one.skin.capture-frame')
const shaderPrewarm = Symbol.for('one.skin.prewarm-shader')

export function installSkinFrameCapture(capture: Capture) {
  Reflect.set(globalThis, frameCapture, capture)
}

export function captureSkinFrame(element: HTMLStyleElement | null) {
  const capture: Capture | undefined = Reflect.get(globalThis, frameCapture)
  return capture?.(element)
}

export function installSkinShaderPrewarm(prewarm: ShaderPrewarm) {
  Reflect.set(globalThis, shaderPrewarm, prewarm)
}

export function prewarmSkinShaders(skin: Skin | null | undefined) {
  const prewarm: ShaderPrewarm | undefined = Reflect.get(globalThis, shaderPrewarm)
  if (!prewarm) return
  const ripple = skinRippleProgram()
  prewarm(ripple.wgsl, ripple.data.byteLength, true)
  if (!skin) return
  const seen = new Set<string>()
  for (const role of skin.roles.values()) {
    for (const layer of [...role.underlays, ...role.overlays]) {
      const shader = layer.shader
      if (!shader) continue
      const backdrop = Boolean(shader.effect)
      const uniformNames = Object.keys(shader.uniforms ?? {})
      const dedupeKey = `${backdrop ? 1 : 0}:${uniformNames.join(',')}:${shader.source}`
      if (seen.has(dedupeKey)) continue
      seen.add(dedupeKey)
      const zeroUniforms = Object.fromEntries(uniformNames.map((name) => [name, 0]))
      const { wgsl, data } = shaderProgram(
        shader.source,
        zeroUniforms,
        backdrop ? 'backdrop' : 'none',
      )
      prewarm(wgsl, data.byteLength, backdrop)
    }
  }
}
