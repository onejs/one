import { namedText, typeText, type SwiftType } from './types'
import type { Index } from './bridge'

export function functionOf(
  type: SwiftType,
): { fn: Extract<SwiftType, { k: 'function' }>; optional: boolean } | null {
  if (type.k === 'function') return { fn: type, optional: false }
  if (type.k === 'optional' && type.t.k === 'function')
    return { fn: type.t, optional: true }
  return null
}

export function swiftType(type: SwiftType, index?: Index): string {
  const render = (value: SwiftType) => swiftType(value, index)
  if (type.k === 'optional') return `(${render(type.t)})?`
  if (type.k === 'function')
    return `${type.sendable ? '@Sendable ' : ''}(${type.params.map((p) => `${p.t.k === 'function' && p.t.escaping ? '@escaping ' : ''}${render(p.t)}`).join(', ')})${type.async ? ' async' : ''}${type.throws ? ' throws' : ''} -> ${render(type.result)}`
  if (type.k === 'array') return `[${render(type.t)}]`
  if (type.k === 'dictionary') return `[${render(type.key)}: ${render(type.value)}]`
  if (type.k === 'tuple')
    return `(${type.items.map((p) => `${p.label ? `${p.label}: ` : ''}${render(p.t)}`).join(', ')})`
  if (type.k === 'named') {
    const declaration = type.usr?.startsWith('c:objc(') ? index?.get(type.usr) : undefined
    // declaration fragments can still carry the objective-c spelling after a swift rename.
    if (declaration && !type.segments) {
      const path = declaration.path.join('.')
      if (type.name !== path && !type.name.endsWith(`.${path}`))
        return namedText({ ...type, name: `${declaration.module}.${path}` }, render)
    }
    return namedText(type, render)
  }
  return typeText(type)
}

export function swiftPropertyType(type: SwiftType, index: Index): string | undefined {
  const spelling = swiftType(type, index)
  // symbol graphs can expose the clang spelling of a property refined in swift.
  return /\b__\w/.test(spelling) ? undefined : spelling
}

export function needsOutputConversion(type: SwiftType): boolean {
  if (type.k === 'function' || type.k === 'tuple') return true
  if (type.k === 'array' || type.k === 'optional') return needsOutputConversion(type.t)
  if (type.k === 'dictionary') return needsOutputConversion(type.value)
  return false
}

// keep the native function typed until its arguments and result have crossed the wire.
export function outputValue(type: SwiftType, value: string): string {
  if (!needsOutputConversion(type)) return value
  if (type.k === 'optional' || type.k === 'array')
    return `(${value}).map { v in ${outputValue(type.t, 'v')} }`
  if (type.k === 'dictionary')
    return `(${value}).mapValues { v in ${outputValue(type.value, 'v')} }`
  if (type.k === 'tuple') {
    if (!type.items.length) return 'c.void'
    const values = type.items.map((item, i) => `c.out(${outputValue(item.t, `v.${i}`)})`)
    const named = type.items.every((item) => item.label)
    const encoded = named
      ? `[${values.map((v, i) => `${JSON.stringify(type.items[i].label)}: ${v}`).join(', ')}] as [String: Any]`
      : `[${values.join(', ')}] as [Any]`
    // evaluate a getter or async result once and preserve each element's
    // declared class type through out's class-preserving overload.
    return `({ (v: ${swiftType(type)}) in ${encoded} })(${value})`
  }
  if (type.k !== 'function') return value
  const args = type.params.map((p, i) => {
    const callback = functionOf(p.t)
    if (callback) {
      const names = callback.fn.params.map((_, n) => `a${n}`)
      const closure = `({ [f = try c.callback(${i})] ${names.length ? `${names.join(', ')} in ` : 'in '}f(${names.map((n, at) => outputValue(callback.fn.params[at].t, n)).join(', ')}) } as ${swiftType(callback.fn)})`
      return callback.optional ? `(c.has(${i}) ? ${closure} : nil)` : closure
    }
    return `(try c.arg(${i}) as ${swiftType(p.t)})`
  })
  const invoke = `${type.throws ? 'try ' : ''}await f(${args.join(', ')})`
  const voidResult =
    (type.result.k === 'named' && type.result.name === 'Void') ||
    (type.result.k === 'tuple' && !type.result.items.length)
  const body = voidResult
    ? `${invoke}; return c.void`
    : `let r = ${invoke}; return c.out(${outputValue(type.result, 'r')})`
  return `OneSDKCallable.capture(${value}) { f, c in ${body} }`
}
