import { findHostInstance, PeachInstance } from '../web/react-client'

let nextTag = 2
const tags = new WeakMap<PeachInstance, number>()
const instances = new Map<number, WeakRef<PeachInstance>>()
const collected = new FinalizationRegistry<number>((tag) => {
  instances.delete(tag)
})

export function tagForInstance(host: PeachInstance): number | null {
  if (host.container.nodes.get(host.node) !== host) return null
  let tag = tags.get(host)
  if (tag === undefined) {
    tag = nextTag
    nextTag += 2
    tags.set(host, tag)
    collected.register(host, tag)
  }
  instances.set(tag, new WeakRef(host))
  return tag
}

export function instanceForTag(tag: number): PeachInstance | null {
  const instance = instances.get(tag)?.deref()
  if (!instance || instance.container.nodes.get(instance.node) !== instance) {
    instances.delete(tag)
    return null
  }
  return instance
}

export function findNodeHandle(component: unknown): number | null {
  if (component == null) return null
  if (typeof component === 'number') return component
  if (typeof component === 'object') {
    const nativeScrollRef: unknown = Reflect.get(component, 'getNativeScrollRef')
    if (typeof nativeScrollRef === 'function')
      return findNodeHandle(nativeScrollRef.call(component))
    const canonical: unknown = Reflect.get(component, 'canonical')
    if (canonical && typeof canonical === 'object') {
      const tag: unknown = Reflect.get(canonical, 'nativeTag')
      if (typeof tag === 'number') return tag
    }
    const tag: unknown = Reflect.get(component, '__nativeTag')
    if (typeof tag === 'number') return tag
  }
  const host =
    component instanceof PeachInstance ? component : findHostInstance(component)
  return host ? tagForInstance(host) : null
}
