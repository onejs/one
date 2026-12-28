type Listener = (event: Event) => void
type Phase = {
  type: string
  capture: boolean
  handlers: WeakMap<EventTarget, Listener>
  listen: Listener
}
type Portal = { path: EventTarget[]; root: EventTarget }
const portals = new Map<EventTarget, Portal>()
const phases = new Map<string, Phase>()

type Route = {
  target: EventTarget | null
  child: EventTarget
  nodes: EventTarget[]
  outer: (EventTarget | undefined)[]
}
const routes = new WeakMap<Event, Route>()

// a click can remove its own portal before the browser calls the next listener
export function portalRoute(native: Event, actual?: (EventTarget | undefined)[]) {
  const prior = routes.get(native)
  if (prior && prior.target === native.target) return prior
  if (!portals.size) return
  const path = actual ?? native.composedPath()
  for (const child of path) {
    if (!child) continue
    const portal = portals.get(child)
    if (!portal) continue
    const start = path.indexOf(child)
    const end = path.indexOf(portal.root, start + 1)
    const route = {
      target: native.target,
      child,
      nodes: path
        .slice(0, start)
        .filter((node) => node !== undefined)
        .concat(portal.path),
      outer: path.slice(end < 0 ? start + 1 : end),
    }
    routes.set(native, route)
    return route
  }
}

export function mountPortalChild(
  child: EventTarget,
  parents: EventTarget[],
  root: EventTarget,
) {
  portals.set(child, { path: [child, ...parents], root })
  for (const { type, capture, listen } of phases.values())
    child.addEventListener(type, listen, capture)
}

export function forgetPortalChild(child: EventTarget) {
  if (portals.delete(child))
    for (const { type, capture, listen } of phases.values())
      child.removeEventListener(type, listen, capture)
}

function createPhase(type: string, capture: boolean) {
  const handlers = new WeakMap<EventTarget, Listener>()
  const listen = (native: Event) => {
    const current = native.currentTarget!
    const route = (capture || native.bubbles) && portalRoute(native)
    if (route && !route.outer.includes(current)) {
      // deliver this phase at the portal boundary, leaving native listeners alone
      if (current !== route.child) return
      const calls: [EventTarget, Listener][] = []
      for (const target of route.nodes) {
        const handler = handlers.get(target)
        if (handler) calls.push([target, handler])
      }
      if (capture) calls.reverse()
      dispatchListeners(native, type, calls)
      return
    }
    const handler = handlers.get(current)
    if (!handler) return
    if (!('nativeEvent' in native))
      Object.defineProperty(native, 'nativeEvent', { value: native })
    handler(native)
  }
  for (const child of portals.keys()) child.addEventListener(type, listen, capture)
  return { type, capture, handlers, listen }
}

export function listenTo(
  node: Element,
  name: string,
  type: string,
  capture: boolean,
  listener: Listener,
) {
  let phase = phases.get(name)
  if (!phase) {
    phase = createPhase(type, capture)
    phases.set(name, phase)
  }
  phase.handlers.set(node, listener)
  node.addEventListener(type, phase.listen, capture)
  return () => {
    phase.handlers.delete(node)
    if (!portals.has(node)) node.removeEventListener(type, phase.listen, capture)
  }
}

export function dispatchListeners(
  native: Event,
  type: string,
  calls: [EventTarget, Listener][],
) {
  let current: EventTarget | null = null
  let stopped = false
  try {
    if (!calls.length) return
    const event = new Proxy(native, {
      get(target, key) {
        if (key === 'type') return type
        if (key === 'nativeEvent') return native
        if (key === 'currentTarget') return current
        if (key === 'stopPropagation')
          return () => {
            stopped = true
            target.stopPropagation()
          }
        if (key === 'isPropagationStopped') return () => stopped
        if (key === 'isDefaultPrevented') return () => target.defaultPrevented
        const value = Reflect.get(target, key, target)
        return typeof value === 'function' ? value.bind(target) : value
      },
    })
    for (const [node, listener] of calls) {
      if (stopped && current !== node) break
      current = node
      try {
        listener(event)
      } catch (error) {
        reportError(error)
      }
    }
  } finally {
    current = null
  }
}
