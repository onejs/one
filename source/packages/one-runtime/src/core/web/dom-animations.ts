import {
  AnimationCommand,
  type AnimationState,
  type PeachCore,
  type PeachNode,
} from '../../web/coreContract'
import { getNativeCssCompiler } from './pcss-runtime'
import type { KeyframeRecord } from './pcss-compile'
import type { DOMDeclaration } from './pcssContract'

type AnimationTarget = {
  readonly container: { core: PeachCore }
  readonly node: PeachNode
}
const animations = new WeakMap<AnimationTarget, Map<number, ElementAnimation>>()
const states = ['idle', 'running', 'paused', 'finished'] as const
const fills = ['none', 'backwards', 'forwards', 'both']
const directions = ['normal', 'reverse', 'alternate', 'alternate-reverse']

function normalizeFrames(source: Keyframe[] | PropertyIndexedKeyframes | null) {
  const frames: KeyframeRecord[] = []
  const property = (name: string) =>
    name === 'cssFloat'
      ? 'float'
      : name.startsWith('--')
        ? name
        : name.replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase())
  const read = (frame: Keyframe, offset: number) => {
    const declarations: DOMDeclaration[] = []
    for (const [name, value] of Object.entries(frame)) {
      if (name === 'offset' || name === 'composite') continue
      declarations.push([
        name === 'easing' ? 'animation-timing-function' : property(name),
        String(value),
      ])
    }
    return { offset, declarations }
  }
  if (Array.isArray(source)) {
    const offsets = source.map((frame) =>
      frame.offset == null ? null : Number(frame.offset),
    )
    let prior = 0
    for (const offset of offsets) {
      if (offset === null) continue
      if (!Number.isFinite(offset) || offset < prior || offset > 1)
        throw new TypeError('Keyframe offsets must be ordered and between 0 and 1.')
      prior = offset
    }
    if (!offsets.length) return frames
    offsets[offsets.length - 1] ??= 1
    offsets[0] ??= 0
    for (let start = 0; start < offsets.length - 1;) {
      let end = start + 1
      while (offsets[end] === null) end++
      for (let index = start + 1; index < end; index++)
        offsets[index] =
          offsets[start]! +
          ((offsets[end]! - offsets[start]!) * (index - start)) / (end - start)
      start = end
    }
    return source.map((frame, index) => read(frame, offsets[index]!))
  }
  const indexed = new Map<number, Record<string, string>>()
  for (const [name, value] of Object.entries(source ?? {})) {
    if (name === 'offset' || name === 'easing' || name === 'composite') continue
    const values: unknown[] = Array.isArray(value) ? value : [value]
    for (let index = 0; index < values.length; index++) {
      const offset = values.length === 1 ? 1 : index / (values.length - 1)
      const frame = indexed.get(offset) ?? {}
      frame[property(name)] = String(values[index])
      indexed.set(offset, frame)
    }
  }
  const sorted = [...indexed].sort(([left], [right]) => left - right)
  const { offset, easing } = source ?? {}
  return sorted
    .map(([fraction, frame], index) => {
      const adjusted = (Array.isArray(offset) ? offset[index] : offset) ?? fraction
      const curve = Array.isArray(easing) ? easing[index % easing.length] : easing
      if (!Number.isFinite(adjusted) || adjusted < 0 || adjusted > 1)
        throw new TypeError('Keyframe offsets must be between 0 and 1.')
      return read({ ...frame, ...(curve ? { easing: curve } : {}) }, adjusted)
    })
    .sort((a, b) => a.offset - b.offset)
}

export class ElementAnimation {
  onfinish: ((event: Event) => void) | null = null
  oncancel: ((event: Event) => void) | null = null
  private promise?: Promise<ElementAnimation>
  private resolve?: (animation: ElementAnimation) => void
  private reject?: (error: DOMException) => void
  private notified = false
  private rate = 1

  constructor(
    private readonly target: AnimationTarget,
    private readonly handle: number,
    readonly id: string,
    readonly effect: {
      getComputedTiming(): { endTime: number }
      target: AnimationTarget
    },
  ) {}

  private update(command: AnimationCommand, value = 0): AnimationState {
    return this.target.container.core.cssAnimation!(
      this.target.node,
      this.handle,
      command,
      value,
    )
  }

  get currentTime() {
    const [state, time] = this.update(AnimationCommand.read)
    return state ? time : null
  }

  set currentTime(value: number | null) {
    if (value === null) return
    this.update(AnimationCommand.seek, Number(value))
    this.track()
  }

  get playbackRate() {
    return this.rate
  }

  set playbackRate(value: number) {
    if (!Number.isFinite(value)) throw new TypeError('Expected a finite playback rate.')
    this.rate = value
    this.update(AnimationCommand.rate, value)
    this.track()
  }

  get playState() {
    return states[this.update(AnimationCommand.read)[0]] ?? 'idle'
  }

  get finished() {
    if (this.playState === 'finished') return (this.promise ??= Promise.resolve(this))
    return (this.promise ??= new Promise((resolve, reject) => {
      this.resolve = resolve
      this.reject = reject
    }))
  }

  pause() {
    this.update(AnimationCommand.pause)
  }

  play() {
    this.update(AnimationCommand.play)
    this.track()
  }

  finish() {
    if (this.effect.getComputedTiming().endTime === Infinity || !this.rate)
      throw new DOMException(
        'The animation cannot finish at this playback rate.',
        'InvalidStateError',
      )
    this.update(AnimationCommand.finish)
    this.sync()
  }

  cancel() {
    if (this.playState === 'idle') return
    this.update(AnimationCommand.cancel)
    animations.get(this.target)?.delete(this.handle)
    this.reject?.(new DOMException('The animation was canceled.', 'AbortError'))
    this.promise = this.resolve = this.reject = undefined
    if (this.oncancel) queueMicrotask(() => this.oncancel?.(new Event('cancel')))
  }

  reverse() {
    this.playbackRate = this.rate ? -this.rate : -1
    this.play()
  }

  track() {
    if (this.notified && this.playState !== 'finished') {
      this.notified = false
      this.promise = this.resolve = this.reject = undefined
    }
  }

  sync() {
    if (this.notified || this.playState !== 'finished') return
    this.notified = true
    this.resolve?.(this)
    this.resolve = this.reject = undefined
    if (this.onfinish) queueMicrotask(() => this.onfinish?.(new Event('finish')))
  }
}

export function animateElement(
  target: AnimationTarget,
  frames: Keyframe[] | PropertyIndexedKeyframes | null,
  options: number | KeyframeAnimationOptions = {},
) {
  const settings = typeof options === 'number' ? { duration: options } : options
  const duration = settings.duration === 'auto' ? 0 : Number(settings.duration ?? 0)
  const delay = Number(settings.delay ?? 0)
  const iterations = Number(settings.iterations ?? 1)
  const direction = directions.indexOf(settings.direction ?? 'normal')
  const fill = fills.indexOf(
    settings.fill === 'auto' ? 'none' : (settings.fill ?? 'none'),
  )
  const easing = String(settings.easing ?? 'linear')
  const { core } = target.container
  if (!core.cssAnimate || !core.cssAnimation)
    throw new DOMException(
      'The host does not support this animation.',
      'NotSupportedError',
    )
  const records = getNativeCssCompiler().compileStylesheetRecords(
    '',
    core.styleSchema(),
    {
      keyframes: normalizeFrames(frames),
    },
  )
  const handle = core.cssAnimate(target.node, records, {
    duration,
    delay,
    iterations,
    direction,
    fill,
    easing,
  })
  if (!handle) throw new TypeError('Invalid keyframe animation options.')
  const endTime = Math.max(0, delay + duration * iterations)
  const animation = new ElementAnimation(target, handle, settings.id ?? '', {
    getComputedTiming: () => ({ endTime }),
    target,
  })
  let effects = animations.get(target)
  if (!effects) {
    hasAnimations = true
    animations.set(target, (effects = new Map()))
  }
  effects.set(handle, animation)
  return animation
}

export function elementAnimations(target: AnimationTarget) {
  return [...(animations.get(target)?.values() ?? [])].filter(
    (animation) => animation.playState !== 'idle',
  )
}

export function finishAnimation(target: AnimationTarget, id: number) {
  animations.get(target)?.get(id)?.sync()
}

let hasAnimations = false

export function releaseAnimations(target: AnimationTarget) {
  if (!hasAnimations) return
  animations.get(target)?.forEach((animation) => animation.cancel())
}
