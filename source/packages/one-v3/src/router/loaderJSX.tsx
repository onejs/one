import { loaderJSXBrand } from '@one/route-manifest/loaders'
import * as React from 'react'
import type { JSXEnvelope, JSXEnvelopeNode } from './loaderJSXTypes'
import type { InitialRouteData } from '@one/route-manifest/loaders'

declare global {
  var __one_server_context__: InitialRouteData | undefined
}

const platform = process.env.ONE_PLATFORM
const isNative = platform !== undefined && platform !== 'web'

export type RevivedLoaderData<T> = T extends JSXEnvelope
  ? React.ReactNode
  : // a branded string also extends object
    T extends string | number | bigint | boolean | ((...args: any[]) => any)
    ? T
    : T extends readonly unknown[]
      ? { [K in keyof T]: RevivedLoaderData<T[K]> }
      : T extends object
        ? { [K in keyof T]: RevivedLoaderData<T[K]> }
        : T

type ClientModule = Record<string, any>
type ClientEntry = ClientModule | (() => Promise<ClientModule>)

const modules = new Map<string, ClientEntry>()
const lazyComponents = new Map<string, React.ComponentType<any>>()
const universal = new Map<string, React.ComponentType<any>>()

/** register the exports of a `use client` module. a loader function code-splits it, a namespace is eager. */
export function registerLoaderClientModule(path: string, entry: ClientEntry) {
  if (typeof modules.get(path) !== 'function') modules.set(path, entry)
}

/** register a single component under an exact client id, used for the universal preset */
export function registerLoaderClient(id: string, component: React.ComponentType<any>) {
  Object.assign(component, { __oneClientId: id })
  universal.set(id, component)
}

function resolveClient(id: string): React.ComponentType<any> | undefined {
  const direct = universal.get(id)
  if (direct) return direct

  const split = id.lastIndexOf('#')
  if (split < 0) return
  const path = id.slice(0, split)
  const name = id.slice(split + 1)
  const entry = modules.get(path)
  if (!entry) return

  if (typeof entry !== 'function') return entry[name]

  let lazy = lazyComponents.get(id)
  if (!lazy) {
    lazy = React.lazy(() => entry().then((mod: ClientModule) => ({ default: mod[name] })))
    lazyComponents.set(id, lazy)
  }
  return lazy
}

export type LoaderJSXSlots = Record<string, React.ComponentType<any> | React.ReactElement>

export function isLoaderJSXEnvelope(value: unknown): value is JSXEnvelope {
  return (
    typeof value === 'object' && value !== null && Object.hasOwn(value, loaderJSXBrand)
  )
}

function reviveValue(value: unknown, slots: LoaderJSXSlots | undefined): unknown {
  if (value === null || typeof value !== 'object') return value
  if (isLoaderJSXEnvelope(value)) return reviveNode(value.__oneJSX, slots)
  if (Array.isArray(value)) return value.map((item) => reviveValue(item, slots))
  return reviveProps(value, slots)
}

function reviveProps(props: object, slots: LoaderJSXSlots | undefined) {
  return Object.fromEntries(
    Object.entries(props).map(([key, value]: [string, unknown]) => [
      key,
      reviveValue(value, slots),
    ]),
  )
}

function reviveChildren(nodes: JSXEnvelopeNode[], slots: LoaderJSXSlots | undefined) {
  return nodes.map((node) => reviveNode(node, slots))
}

const DISPLAY_CONTENTS: React.CSSProperties = { display: 'contents' }
const EMPTY_HTML = { __html: '' }
let clientHydrated = false

function SkewFallback(props: { children: React.ReactNode }) {
  const [hydrated, setHydrated] = React.useState(
    () => clientHydrated || globalThis.__one_server_context__?.mode === 'spa',
  )
  React.useEffect(() => {
    clientHydrated = true
    if (!hydrated) setHydrated(true)
  }, [hydrated])
  if (!hydrated) {
    return React.createElement('span', {
      style: DISPLAY_CONTENTS,
      dangerouslySetInnerHTML: EMPTY_HTML,
      suppressHydrationWarning: true,
    })
  }
  return React.createElement('span', { style: DISPLAY_CONTENTS }, props.children)
}

// a node's key rides in its props. wrappers and fallbacks revive in place of
// the keyed element, so the key has to land on them or list identity is lost.
function withRevivedKey(node: React.ReactNode, key: unknown): React.ReactNode {
  if (typeof key !== 'string' || !React.isValidElement<Record<string, unknown>>(node))
    return node
  return node.key === key ? node : React.cloneElement(node, { key })
}

function reviveNode(
  node: JSXEnvelopeNode,
  slots: LoaderJSXSlots | undefined,
): React.ReactNode {
  if (node === null || typeof node !== 'object') return node
  switch (node[0]) {
    case 'h': {
      const [, type, props, ...children] = node
      return React.createElement(
        type,
        reviveProps(props, slots),
        ...reviveChildren(children, slots),
      )
    }
    case 'f': {
      const [, ...children] = node
      return React.createElement(React.Fragment, null, ...reviveChildren(children, slots))
    }
    case 'c': {
      const [, id, props, fallback] = node
      const hasFallback = node.length > 3 && fallback !== undefined
      const fallbackNode =
        hasFallback && fallback !== null ? reviveNode(fallback, slots) : null
      const Component = resolveClient(id)

      if (!Component) {
        if (!hasFallback) return null
        if (isNative) return withRevivedKey(fallbackNode, props.key)
        if (typeof document === 'undefined') {
          return withRevivedKey(
            React.createElement('span', { style: DISPLAY_CONTENTS }, fallbackNode),
            props.key,
          )
        }
        return withRevivedKey(
          React.createElement(SkewFallback, null, fallbackNode),
          props.key,
        )
      }

      const element = React.createElement(Component, reviveProps(props, slots))
      const inner =
        !isNative ||
        Object.is(Reflect.get(Component, '$$typeof'), Symbol.for('react.lazy'))
          ? React.createElement(React.Suspense, { fallback: fallbackNode }, element)
          : element
      if (hasFallback && !isNative) {
        return withRevivedKey(
          React.createElement('span', { style: DISPLAY_CONTENTS }, inner),
          props.key,
        )
      }
      return withRevivedKey(inner, props.key)
    }
    case 's': {
      const [, name, props, fallback] = node
      const slot = slots?.[name]
      const fallbackNode = fallback ? reviveNode(fallback, slots) : null
      if (slot === undefined) return withRevivedKey(fallbackNode, props.key)
      if (React.isValidElement(slot)) return withRevivedKey(slot, props.key)
      return React.createElement(slot, reviveProps(props, slots), fallbackNode)
    }
  }
  return null
}

const NO_SLOTS = {}
const envelopeMemo = new WeakMap<object, WeakMap<object, React.ReactNode>>()

/** revive an envelope to elements. memoized by envelope (and slots) reference so renders stay stable. */
export function reviveLoaderJSX(
  envelope: JSXEnvelope,
  slots?: LoaderJSXSlots,
): React.ReactNode {
  if (!isLoaderJSXEnvelope(envelope)) return null
  let bySlots = envelopeMemo.get(envelope)
  if (!bySlots) {
    bySlots = new WeakMap()
    envelopeMemo.set(envelope, bySlots)
  }
  const key = slots ?? NO_SLOTS
  if (bySlots.has(key)) return bySlots.get(key)
  const revived = reviveNode(envelope.__oneJSX, slots)
  bySlots.set(key, revived)
  return revived
}

const dataMemo = new WeakMap<object, unknown>()

function containsEnvelope(value: unknown): boolean {
  if (value === null || typeof value !== 'object') return false
  if (isLoaderJSXEnvelope(value)) return true
  if (Array.isArray(value)) return value.some(containsEnvelope)
  for (const key in value)
    if (Object.hasOwn(value, key) && containsEnvelope(Reflect.get(value, key)))
      return true
  return false
}

/**
 * Replace every envelope inside loader data with its revived elements.
 * Data without envelopes is returned as-is, and the result is memoized per data reference.
 */
export function reviveLoaderData<T>(data: T): RevivedLoaderData<T>
export function reviveLoaderData(data: unknown): unknown {
  if (data === null || typeof data !== 'object') return data
  if (dataMemo.has(data)) return dataMemo.get(data)
  const result = containsEnvelope(data) ? reviveValue(data, undefined) : data
  dataMemo.set(data, result)
  return result
}

/** render a loader envelope, optionally filling named slots with client components */
export function ServerJSX(props: { value: JSXEnvelope; slots?: LoaderJSXSlots }) {
  React.useEffect(() => {
    clientHydrated = true
  }, [])
  return <>{reviveLoaderJSX(props.value, props.slots)}</>
}
