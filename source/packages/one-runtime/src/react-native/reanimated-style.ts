import { LAYOUT_LENGTH_KEYS } from '@one/runtime/core/style/layout-keys'
import {
  bindMotion,
  bindNumber,
  MOTION_PROPERTIES,
  type StyleBinding,
  type Value,
} from '@one/runtime/value/client'
import { StyleUnit, type PeachCore } from '@one/runtime/web/coreContract'
import {
  registerAnimatedRnStyleResolver,
  type AnimatedRnStyleResult,
} from '@one/runtime/web/rn-inline-style'
import { STYLE_ENTRIES } from '../core/style/schema-source'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'

type AnimatedStyle = {
  source: Value<NativeStyle>
  outputs?: Map<string, Value<number>>
  bindings: Map<string, readonly StyleBinding[] | null>
  observe: boolean
}
const animatedStyles = new WeakMap<object, AnimatedStyle>()
export function registerAnimatedStyle(
  initial: object,
  source: Value<NativeStyle>,
  outputs?: Map<string, Value<number>>,
  observe = false,
): void {
  animatedStyles.set(initial, { source, outputs, bindings: new Map(), observe })
}
function hasAnimatedStyle(input: unknown): boolean {
  if (Array.isArray(input)) return input.some(hasAnimatedStyle)
  return typeof input === 'object' && input !== null && animatedStyles.has(input)
}
export function attachAnimatedStyleInputs(
  input: StyleProp<NativeStyle>,
  core: PeachCore,
): () => void {
  const sources = new Set<Value<NativeStyle>>()
  function visit(style: StyleProp<NativeStyle>): void {
    if (Array.isArray(style)) {
      for (const item of style) visit(item)
    } else if (style && typeof style === 'object') {
      const owner = animatedStyles.get(style)
      if (owner?.observe) sources.add(owner.source)
    }
  }
  visit(input)
  const releases = [...sources].map((source) => {
    source.attach(core)
    const unsubscribe = source.subscribe(() => {})
    return () => {
      unsubscribe()
      source.detach(core)
    }
  })
  return () => {
    for (const release of releases) release()
  }
}
function resolveAnimatedStyle(input: unknown): AnimatedRnStyleResult {
  const flat: Record<string, unknown> = {},
    owners = new Map<string, AnimatedStyle | undefined>()
  function visit(style: unknown): void {
    if (Array.isArray(style)) {
      for (const item of style) visit(item)
      return
    }
    if (!style || typeof style !== 'object') return
    const owner = animatedStyles.get(style)
    const current = owner?.source.get() ?? style
    Object.assign(flat, current)
    for (const key of Object.keys(current)) owners.set(key, owner)
  }
  visit(input)
  const bound: StyleBinding[] = []
  const dynamicSources = new Set<Value<unknown>>()
  for (const [key, field] of STYLE_ENTRIES) {
    const owner = owners.get(key)
    if (!owner) continue
    let entries = owner.bindings.get(key)
    if (entries === undefined) {
      const outputs = [...(owner.outputs ?? [])].filter(
        ([path]) => path.split('.')[0] === key,
      )
      const properties = outputs.flatMap(([path, source]) =>
        (MOTION_PROPERTIES[path.split('.').at(-1)!] ?? []).map((property) => ({
          property,
          source,
        })),
      )
      if (
        outputs.length &&
        outputs.every(([, source]) => typeof source.get() === 'number') &&
        properties.length >= outputs.length &&
        new Set(properties.map((entry) => entry.property)).size === properties.length
      )
        entries = properties.map(({ property, source }) => bindMotion(property, source))
      else if (
        outputs.length === 1 &&
        typeof outputs[0]![1].get() === 'number' &&
        outputs[0]![0] === key &&
        (field.kind === 'number' || field.kind === 'length')
      )
        entries = [
          bindNumber(
            key,
            outputs[0]![1],
            field.kind === 'length' || LAYOUT_LENGTH_KEYS.has(key)
              ? StyleUnit.point
              : StyleUnit.number,
          ),
        ]
      else entries = null
      owner.bindings.set(key, entries)
    }
    if (entries) {
      Reflect.deleteProperty(flat, key)
      bound.push(...entries)
    } else {
      dynamicSources.add(owner.source)
    }
  }
  return { style: flat, bindings: bound, sources: [...dynamicSources] }
}

registerAnimatedRnStyleResolver((input) =>
  hasAnimatedStyle(input) ? resolveAnimatedStyle(input) : undefined,
)
