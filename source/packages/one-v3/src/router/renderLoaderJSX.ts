import { brandLoaderJSX, loaderJSXBrand } from '@one/route-manifest/loaders'
import * as React from 'react'
import type { JSXEnvelope, JSXEnvelopeNode } from './loaderJSXTypes'

const CLIENT_ID = '__oneClientId'

type SlotProps = { name: string; children?: React.ReactNode; [key: string]: unknown }

/** a named hole the client fills in with a component, rendered as `children` until then */
export function JSXSlot(_props: SlotProps): React.ReactElement {
  throw new Error('[one] JSXSlot only works inside a tree passed to renderJSX')
}

/** shows `fallback` in place of a client component whose id the running client does not know */
export function ClientFallback(_props: {
  fallback: React.ReactNode
  children?: React.ReactNode
}): React.ReactElement {
  throw new Error('[one] ClientFallback only works inside a tree passed to renderJSX')
}

// hooks that need a client runtime. everything else (useId, useMemo, use, ...) is fine on a server.
const REJECTED_HOOKS = [
  'useState',
  'useReducer',
  'useRef',
  'useEffect',
  'useLayoutEffect',
  'useInsertionEffect',
  'useImperativeHandle',
  'useSyncExternalStore',
  'useTransition',
  'useDeferredValue',
  'useOptimistic',
  'useActionState',
  'useContext',
  'useDebugValue',
  'useEffectEvent',
] as const

function createServerDispatcher(componentName: string) {
  const dispatcher: Record<PropertyKey, unknown> = {
    useId: () => '',
    useMemo: (fn: () => any) => fn(),
    useCallback: (fn: any) => fn,
    use: (usable: any) => {
      if (usable && typeof usable.then === 'function') {
        throw new Error(
          `[one] renderJSX: use(promise) is not supported in <${componentName}>. Make the component async and await it.`,
        )
      }
      throw new Error(
        `[one] renderJSX: use(context) is not supported in <${componentName}>.`,
      )
    },
    readContext: () => {
      throw new Error(`[one] renderJSX: context is not available in <${componentName}>.`)
    },
  }
  for (const hook of REJECTED_HOOKS) {
    dispatcher[hook] = () => {
      throw new Error(
        `[one] renderJSX: <${componentName}> called ${hook}, which only works in a client component. ` +
          `Add 'use client' to the file that exports <${componentName}>, or remove the hook.`,
      )
    }
  }
  return dispatcher
}

type DispatcherStore = {
  getStore(): Record<PropertyKey, unknown> | undefined
  run<T>(store: Record<PropertyKey, unknown>, fn: () => T): T
}

let dispatcherStore: DispatcherStore | null | undefined
function getDispatcherStore(): DispatcherStore | null {
  if (dispatcherStore !== undefined) return dispatcherStore
  const ALS =
    globalThis.process?.getBuiltinModule?.('node:async_hooks')?.AsyncLocalStorage
  const store: DispatcherStore | null = ALS
    ? new ALS<Record<PropertyKey, unknown>>()
    : null
  dispatcherStore = store
  return store
}

let activeRenderWalks = 0
let savedBaseDispatcher: unknown = null

const delegatingServerDispatcher = /* @__PURE__ */ new Proxy(
  {},
  {
    get(_target, prop) {
      const local = getDispatcherStore()?.getStore()
      if (local) return local[prop]
      if (savedBaseDispatcher && typeof savedBaseDispatcher === 'object')
        return Reflect.get(savedBaseDispatcher, prop)
    },
  },
)

function reactInternals() {
  const key = '__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE'
  const internals: unknown = Reflect.get(React, key)
  if (internals && typeof internals === 'object' && 'H' in internals) return internals
  throw new Error('[one] renderJSX requires the React 19 dispatcher')
}

function callServerComponent(
  fn: Function,
  props: Record<string, unknown>,
  name: string,
): unknown {
  const dispatcher = createServerDispatcher(name)
  const store = getDispatcherStore()
  if (store) {
    return store.run(dispatcher, () => Reflect.apply(fn, undefined, [props]))
  }
  const internals = reactInternals()
  const previous = internals.H
  internals.H = dispatcher
  try {
    return Reflect.apply(fn, undefined, [props])
  } finally {
    internals.H = previous
  }
}

function typeName(type: unknown): string {
  if ((type && typeof type === 'object') || typeof type === 'function') {
    const name: unknown = Reflect.get(type, 'displayName') ?? Reflect.get(type, 'name')
    if (typeof name === 'string' && name) return name
  }
  return 'Component'
}

function isElement(value: unknown): value is React.ReactElement<Record<string, unknown>> {
  return React.isValidElement(value)
}

function fail(path: string, what: string): never {
  throw new Error(
    `[one] renderJSX: ${what} at ${path} cannot cross to the client. ` +
      `Props passed to client components and slots must be JSON-serializable or React elements.`,
  )
}

function unsupported(path: string, what: string, hint: string): never {
  throw new Error(
    `[one] renderJSX: ${what} at ${path} is not supported in a loader JSX tree. ${hint}`,
  )
}

// keys ride inside the props object: createElement extracts `key` from the config on revive,
// so older clients reading a newer envelope keep list identity too
function withKey(node: JSXEnvelopeNode, key: string | null): JSXEnvelopeNode {
  return key == null || keyOf(node) != null ? node : setKey(node, key)
}

// props cross the wire as json. elements in props are rendered to their own envelope,
// wrapped as { __oneJSX } so the client can tell them from plain arrays.
async function serializeValue(value: any, path: string): Promise<any> {
  if (value === null) return null
  switch (typeof value) {
    case 'string':
    case 'boolean':
      return value
    case 'number':
      if (!Number.isFinite(value)) fail(path, `non-finite number ${value}`)
      return value
    case 'undefined':
      return undefined
    case 'function':
      return fail(path, 'a function')
    case 'symbol':
      return fail(path, 'a symbol')
    case 'bigint':
      return fail(path, 'a bigint')
  }
  if (Object.hasOwn(value, loaderJSXBrand)) return value
  if (isElement(value) || (Array.isArray(value) && value.some(isElement))) {
    return brandLoaderJSX({ __oneJSX: await walk(value, path) })
  }
  if (Array.isArray(value)) {
    return Promise.all(value.map((item, i) => serializeValue(item, `${path}[${i}]`)))
  }
  const proto = Object.getPrototypeOf(value)
  if (proto !== Object.prototype && proto !== null) {
    return fail(path, `an instance of ${proto?.constructor?.name ?? 'a class'}`)
  }
  const out: Record<string, any> = {}
  await Promise.all(
    Object.keys(value).map(async (key) => {
      const serialized = await serializeValue(value[key], `${path}.${key}`)
      if (serialized !== undefined) out[key] = serialized
    }),
  )
  return out
}

async function serializeProps(props: Record<string, any>, path: string, skip?: string) {
  const out: Record<string, any> = {}
  const keys = Object.keys(props).filter((key) => key !== skip)
  // key order stays stable so the envelope is deterministic
  const values = await Promise.all(
    keys.map((key) => serializeValue(props[key], `${path}.${key}`)),
  )
  keys.forEach((key, i) => {
    if (values[i] !== undefined) out[key] = values[i]
  })
  return out
}

async function walkChildren(children: any, path: string): Promise<JSXEnvelopeNode[]> {
  const list = Array.isArray(children) ? children : [children]
  const results = await Promise.all(list.map((child, i) => walk(child, `${path}[${i}]`)))
  // flattening merges sibling groups into one list. scope keys by group the way
  // react does, so two maps sharing ids don't collide and later siblings keep
  // their identity when an earlier list changes length.
  const scoped =
    results.length > 1 && results.some((node) => Array.isArray(node) && node[0] === 'f')
  const flat: JSXEnvelopeNode[] = []
  results.forEach((node, i) => {
    if (node === null) return
    if (Array.isArray(node) && node[0] === 'f') {
      const [, ...group] = node
      if (!scoped) return flat.push(...group)
      group.forEach((child, j) => {
        const key = keyOf(child)
        flat.push(setKey(child, key == null ? `${i}.${j}` : `${i}:${key}`))
      })
    } else {
      flat.push(scoped && keyOf(node) == null ? setKey(node, `.${i}`) : node)
    }
  })
  return flat
}

function keyOf(node: JSXEnvelopeNode): string | null {
  if (!Array.isArray(node) || node[0] === 'f') return null
  return typeof node[2].key === 'string' ? node[2].key : null
}

function setKey(node: JSXEnvelopeNode, key: string): JSXEnvelopeNode {
  if (!Array.isArray(node) || node[0] === 'f') return node
  node[2] = { ...node[2], key }
  return node
}

function withFallback(node: JSXEnvelopeNode, fallback: JSXEnvelopeNode): JSXEnvelopeNode {
  if (Array.isArray(node)) {
    if (node[0] === 'c' && node[3] === undefined) return ['c', node[1], node[2], fallback]
    if (node[0] === 'f') {
      const [, ...children] = node
      return ['f', ...children.map((child) => withFallback(child, fallback))]
    }
  }
  return node
}

async function walk(node: unknown, path: string): Promise<JSXEnvelopeNode> {
  if (node === null || node === undefined || typeof node === 'boolean') return null
  if (typeof node === 'string' || typeof node === 'number') return node
  if (Array.isArray(node)) return ['f', ...(await walkChildren(node, path))]
  if (typeof node === 'object' && 'then' in node && typeof node.then === 'function') {
    return walk(await node, path)
  }
  if (!isElement(node)) return fail(path, `a ${typeof node} child`)

  const { props, key } = node
  const type: unknown = node.type
  const here = `${path}<${typeof type === 'string' ? type : typeName(type)}>`

  if (type === React.Fragment) return ['f', ...(await walkChildren(props.children, here))]

  // server trees resolve inline, so boundaries around them have nothing to wait for
  if (type === React.Suspense || type === React.StrictMode) {
    return ['f', ...(await walkChildren(props.children, here))]
  }

  if (typeof type === 'string') {
    const hostProps = await serializeProps(props, here, 'children')
    return withKey(
      ['h', type, hostProps, ...(await walkChildren(props.children, here))],
      key,
    )
  }

  if (type === JSXSlot) {
    const { name, children, ...rest } = props
    if (typeof name !== 'string' || !name) fail(here, 'a JSXSlot without a string name')
    const slotProps = await serializeProps(rest, here)
    const fallback = children == null ? undefined : await walk(children, here)
    return withKey(
      fallback === undefined || fallback === null
        ? ['s', name, slotProps]
        : ['s', name, slotProps, fallback],
      key,
    )
  }

  if (type === ClientFallback) {
    const fallback = await walk(props.fallback, here)
    return withKey(withFallback(await walk(props.children, here), fallback), key)
  }

  const clientId: unknown =
    ((type !== null && typeof type === 'object') || typeof type === 'function') &&
    Reflect.get(type, CLIENT_ID)
  if (typeof clientId === 'string' && clientId) {
    return withKey(['c', clientId, await serializeProps(props, here)], key)
  }

  // memo, forwardRef: unwrap to the inner component
  if (type && typeof type === 'object') {
    const marker: unknown = Reflect.get(type, '$$typeof')
    if (marker === Symbol.for('react.memo') && 'type' in type) {
      return withKey(await walk({ ...node, type: type.type }, path), key)
    }
    if (
      marker === Symbol.for('react.forward_ref') &&
      'render' in type &&
      typeof type.render === 'function'
    ) {
      return withKey(
        await walk(await callServerComponent(type.render, props, typeName(type)), path),
        key,
      )
    }
    if (
      marker === Symbol.for('react.context') ||
      marker === Symbol.for('react.provider') ||
      marker === Symbol.for('react.consumer')
    ) {
      return unsupported(
        here,
        'a context provider or consumer',
        `Read the value in the loader and pass it down as props, or provide the context inside a 'use client' component.`,
      )
    }
    if (marker === Symbol.for('react.lazy')) {
      return unsupported(
        here,
        'a lazy component',
        `Import the component directly in the loader, or move it behind a 'use client' boundary.`,
      )
    }
    return unsupported(
      here,
      'this component type',
      `Use a function component or a 'use client' component.`,
    )
  }

  if (typeof type === 'function') {
    const prototype: unknown = Reflect.get(type, 'prototype')
    if (prototype && typeof prototype === 'object' && 'isReactComponent' in prototype) {
      return unsupported(
        here,
        `<${typeName(type)}> is a class component`,
        `Server components must be functions. Rewrite it as a function or move it behind a 'use client' boundary.`,
      )
    }
    // async components resolve here; sibling subtrees walk in parallel through Promise.all above
    return withKey(
      await walk(await callServerComponent(type, props, typeName(type)), path),
      key,
    )
  }

  return unsupported(
    here,
    'this element type',
    `Use a host element, a function component or a 'use client' component.`,
  )
}

/**
 * Walk a React element tree on the server and return a JSON envelope for a loader to return.
 * Server components run here; `use client` components and universal primitives stay as references.
 */
export async function renderJSX(element: React.ReactNode): Promise<JSXEnvelope> {
  const internals = reactInternals()
  if (activeRenderWalks === 0) {
    savedBaseDispatcher = internals.H
    internals.H = delegatingServerDispatcher
  }
  activeRenderWalks++
  try {
    return brandLoaderJSX({ __oneJSX: await walk(element, '') })
  } finally {
    activeRenderWalks--
    if (activeRenderWalks === 0) {
      if (internals.H === delegatingServerDispatcher) {
        internals.H = savedBaseDispatcher
      }
      savedBaseDispatcher = null
    }
  }
}
