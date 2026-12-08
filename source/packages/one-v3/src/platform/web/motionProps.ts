import { unitless } from '../../style/unitless'
import { isValue } from '../valueBrand.web'
import type { Value } from '../valueContract'

type Style = Record<string, string | number | undefined>
type Host = HTMLElement | SVGElement
type MotionBinding = {
  key: string
  variable: string
  source: Value<unknown>
  format: (value: unknown) => string
}
type AttachedBinding = {
  source: Value<unknown>
  release: () => void
}
type AttachedHost = {
  token: number
  bindings: Map<string, AttachedBinding>
  shadowBox?: string
}

const attachedHosts = new WeakMap<Host, AttachedHost>()

const transforms = new Map([
  ['x', ['translateX', 'px']],
  ['y', ['translateY', 'px']],
  ['translateX', ['translateX', 'px']],
  ['translateY', ['translateY', 'px']],
  ['translateZ', ['translateZ', 'px']],
  ['scale', ['scale', '']],
  ['scaleX', ['scaleX', '']],
  ['scaleY', ['scaleY', '']],
  ['scaleZ', ['scaleZ', '']],
  ['rotate', ['rotate', 'rad']],
  ['rotateX', ['rotateX', 'rad']],
  ['rotateY', ['rotateY', 'rad']],
  ['rotateZ', ['rotateZ', 'rad']],
])
const colors = new Set(['backgroundColor', 'borderColor', 'shadowColor'])

function attachBinding(
  node: Host,
  { key, variable, source, format }: MotionBinding,
): AttachedBinding {
  const shadow =
    key === 'shadowColor'
      ? node.ownerDocument.defaultView?.getComputedStyle(node).boxShadow
      : undefined
  let inlineShadow: string | undefined
  let appliedShadow: string | undefined
  if (shadow && shadow !== 'none') {
    inlineShadow = node.style.boxShadow
    node.style.boxShadow = shadow.replace(
      /(?:rgba?|hsla?|oklch|oklab|lab|lch|color)\([^)]*\)/g,
      `var(${variable})`,
    )
    appliedShadow = node.style.boxShadow
  }
  const update = (value: unknown) => node.style.setProperty(variable, format(value))
  update(source.get())
  const unsubscribe = source.subscribe(() => update(source.snapshot()))
  return {
    source,
    release() {
      unsubscribe()
      node.style.removeProperty(variable)
      if (inlineShadow !== undefined && node.style.boxShadow === appliedShadow)
        node.style.boxShadow = inlineShadow
    },
  }
}

export function motionProps(type: unknown, props: unknown) {
  if (
    typeof type !== 'string' ||
    !props ||
    typeof props !== 'object' ||
    !('motion' in props)
  )
    return props
  const { motion, ...rest } = props
  if (motion != null && typeof motion !== 'object')
    throw new Error('motion must be a One motion style')

  const ref = 'ref' in rest ? rest.ref : undefined
  const style =
    'style' in rest && rest.style && typeof rest.style === 'object' ? rest.style : {}
  const boxShadow = 'boxShadow' in style ? style.boxShadow : undefined
  const next: Style = { ...style }
  const transform: string[] = []
  const bindings: MotionBinding[] = motion
    ? Object.entries(motion).flatMap(([key, source]) => {
        if (source === undefined) return []
        if (!isValue(source)) throw new Error(`motion.${key} must be a One value`)
        const variable = `--one-motion-${key}`
        const channel = transforms.get(key)
        const suffix = channel?.[1] ?? (unitless.has(key) ? '' : 'px')
        const format = (value: unknown) => {
          if (colors.has(key)) {
            if (
              Array.isArray(value) &&
              value.length === 4 &&
              value.every((part) => typeof part === 'number')
            )
              return `rgba(${value.join(',')})`
            throw new Error(`motion.${key} must be an rgba One value`)
          }
          if (typeof value !== 'number') throw new Error(`motion.${key} must be numeric`)
          return `${value}${suffix}`
        }
        const css = `var(${variable}, ${format(source.get())})`
        if (channel) transform.push(`${channel[0]}(${css})`)
        else if (key !== 'shadowColor') next[key] = css
        return [{ key, variable, source, format }]
      })
    : []
  if (transform.length) {
    const authored =
      typeof next.transform === 'string' && next.transform !== 'none'
        ? next.transform.trim()
        : ''
    next.transform = authored ? `${authored} ${transform.join(' ')}` : transform.join(' ')
  }

  return {
    ...rest,
    style: bindings.length ? next : 'style' in rest ? rest.style : undefined,
    ref(node: Host | null) {
      if (!node) return
      const objectRef =
        ref && typeof ref === 'object' && 'current' in ref ? ref : undefined
      if (objectRef) objectRef.current = node

      let state = attachedHosts.get(node)
      if (!state) {
        state = {
          token: 0,
          bindings: new Map(),
        }
        attachedHosts.set(node, state)
      }
      state.token++

      const nextKeys = new Set(bindings.map((binding) => binding.key))
      for (const [key, entry] of state.bindings) {
        if (!nextKeys.has(key)) {
          entry.release()
          state.bindings.delete(key)
        }
      }
      for (const binding of bindings) {
        const existing = state.bindings.get(binding.key)
        const shadowChanged =
          binding.key === 'shadowColor' && state.shadowBox !== String(boxShadow ?? '')
        if (existing && existing.source === binding.source && !shadowChanged) continue
        existing?.release()
        state.bindings.set(binding.key, attachBinding(node, binding))
        if (binding.key === 'shadowColor') state.shadowBox = String(boxShadow ?? '')
      }

      const token = state.token
      const cleanup = typeof ref === 'function' ? ref(node) : undefined
      return () => {
        if (typeof cleanup === 'function') cleanup()
        else if (typeof ref === 'function') ref(null)
        else if (objectRef) objectRef.current = null
        queueMicrotask(() => {
          const live = attachedHosts.get(node)
          if (!live || live.token !== token) return
          for (const entry of live.bindings.values()) entry.release()
          live.bindings.clear()
          attachedHosts.delete(node)
        })
      }
    },
  }
}
