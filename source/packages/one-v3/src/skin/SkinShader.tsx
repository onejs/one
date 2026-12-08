import { useLayoutEffect, useState } from 'react'
import { Shader, ShaderEffect } from '../platform/Shader'
import { isValue, Values } from '../platform/values'
import type { ShaderUniforms } from '../platform/shaderContract'
import type { Value } from '../platform/valueContract'
import type { ShaderLayer, SkinStateBinding } from './types'

const fill = {
  position: 'absolute',
  inset: 0,
  pointerEvents: 'none',
} satisfies React.CSSProperties

type ExternalReactive = {
  get: () => unknown
  subscribe: (listener: () => void) => () => void
}

type CachedUniform = {
  source: object
  equals: SkinStateBinding['equals']
  value: Value<number>
  external?: ExternalReactive
}

function sampleUniform(current: unknown, equals: SkinStateBinding['equals']): number {
  return equals !== undefined
    ? Number(current === equals)
    : typeof current === 'number' && Number.isFinite(current)
      ? current
      : Number(current === true)
}

function isNumericValue(input: unknown): input is Value<number> {
  if (!isValue(input)) return false
  const current = input.get()
  return typeof current === 'number' && Number.isFinite(current)
}

function asExternalReactive(input: unknown): ExternalReactive | null {
  if (!input || typeof input !== 'object' || !('get' in input) || !('subscribe' in input))
    return null
  const { get, subscribe } = input
  if (typeof get !== 'function' || typeof subscribe !== 'function') return null
  return {
    get: () => get.call(input),
    subscribe: (listener: () => void): (() => void) => subscribe.call(input, listener),
  }
}

export function SkinShader({ shader, state }: { shader: ShaderLayer; state: unknown }) {
  const [cached, setCached] = useState<Readonly<Record<string, CachedUniform>>>({})
  let nextCached: Record<string, CachedUniform> | null = null
  const activeKeys = new Set<string>()

  const resolveDerived = (
    name: string,
    source: object,
    equals: SkinStateBinding['equals'],
    create: () => CachedUniform,
  ): Value<number> => {
    activeKeys.add(name)
    const existing = cached[name]
    if (existing && existing.source === source && Object.is(existing.equals, equals))
      return existing.value
    const created = create()
    if (!nextCached) nextCached = { ...cached }
    nextCached[name] = created
    return created.value
  }

  const uniforms: ShaderUniforms = Object.fromEntries(
    Object.entries(shader.uniforms ?? {}).map(([name, binding]) => {
      if (typeof binding === 'number') return [name, binding]
      const input: unknown =
        state && typeof state === 'object' ? Reflect.get(state, binding.state) : undefined
      const raw: unknown = Array.isArray(input) ? input[0] : input
      if (binding.equals === undefined && isNumericValue(raw)) return [name, raw]
      if (isValue(raw)) {
        const derived = resolveDerived(name, raw, binding.equals, () => ({
          source: raw,
          equals: binding.equals,
          value: Values.derive(() => sampleUniform(raw.get(), binding.equals)),
        }))
        return [name, derived]
      }
      const external = asExternalReactive(raw)
      if (external && raw && typeof raw === 'object') {
        const bridged = resolveDerived(name, raw, binding.equals, () => ({
          source: raw,
          equals: binding.equals,
          value: Values.value(sampleUniform(external.get(), binding.equals)),
          external,
        }))
        return [name, bridged]
      }
      return [name, sampleUniform(raw, binding.equals)]
    }),
  )

  for (const key of Object.keys(cached)) {
    if (!activeKeys.has(key)) {
      if (!nextCached) nextCached = { ...cached }
      delete nextCached[key]
    }
  }
  if (nextCached) setCached(nextCached)

  const liveCache = nextCached ?? cached
  useLayoutEffect(() => {
    const cleanups: (() => void)[] = []
    for (const entry of Object.values(liveCache)) {
      if (!entry.external) continue
      const { external, equals, value } = entry
      const sync = () => value.set(sampleUniform(external.get(), equals))
      sync()
      cleanups.push(external.subscribe(sync))
    }
    return () => {
      for (const cleanup of cleanups) cleanup()
    }
  }, [liveCache])

  const Surface = shader.effect ? ShaderEffect : Shader
  return (
    <Surface
      source={shader.source}
      animated={shader.animated}
      uniforms={uniforms}
      style={fill}
    />
  )
}
