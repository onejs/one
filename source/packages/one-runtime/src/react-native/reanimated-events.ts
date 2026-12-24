import { instanceForTag, tagForInstance } from '@one/runtime/native/tags'
import { runOnUISync } from './worklet-runtime'
import type { PeachNode } from '@one/runtime/web/coreContract'
import type { PeachInstance } from '@one/runtime/web/react-client'

type Event = Record<string, unknown>
type Registration = { node: PeachNode; name: string; handler(event: Event): void }
const registrations = new Map<number, Registration>()
const nodes = new Map<PeachNode, Map<string, Map<number, Registration>>>()
const observers = new Map<PeachNode, Set<(active: boolean) => void>>()
let nextRegistration = 1

export function registerEventHandler(
  handler: (event: Event) => void,
  name: string,
  tag: number,
): number {
  const host = instanceForTag(tag)
  if (!host) throw new Error(`animated event ${name} has no native view ${tag}`)
  const id = nextRegistration++
  const registration = { node: host.node, name, handler }
  const events = nodes.get(host.node) ?? new Map<string, Map<number, Registration>>()
  const handlers = events.get(name) ?? new Map<number, Registration>()
  handlers.set(id, registration)
  events.set(name, handlers)
  nodes.set(host.node, events)
  observers.get(host.node)?.forEach((changed) => changed(true))
  registrations.set(id, registration)
  return id
}

export function unregisterEventHandler(id: number): void {
  const registration = registrations.get(id)
  if (!registration) return
  registrations.delete(id)
  const events = nodes.get(registration.node)!
  const handlers = events.get(registration.name)!
  handlers.delete(id)
  if (!handlers.size) events.delete(registration.name)
  if (!events.size) {
    nodes.delete(registration.node)
    observers.get(registration.node)?.forEach((changed) => changed(false))
  }
}

export function observeAnimatedEvents(
  host: PeachInstance,
  changed: (active: boolean) => void,
) {
  const listeners = observers.get(host.node) ?? new Set<(active: boolean) => void>()
  listeners.add(changed)
  observers.set(host.node, listeners)
  changed(nodes.has(host.node))
  return () => {
    listeners.delete(changed)
    if (!listeners.size) observers.delete(host.node)
  }
}

export function dispatchAnimatedEvent(
  host: PeachInstance,
  name: string,
  payload: object,
): void {
  const handlers = nodes.get(host.node)?.get(name)
  if (!handlers) return
  const event = { target: tagForInstance(host), ...payload, eventName: name }
  handlers.forEach(({ handler }) => runOnUISync(handler, event))
}

export function animatedEventHandler(value: unknown):
  | {
      registerForEvents(tag: number, name: string): void
      unregisterFromEvents(tag: number, name: string): void
    }
  | undefined {
  if (!value || typeof value !== 'object' || !('workletEventHandler' in value)) return
  const handler = value.workletEventHandler
  if (!handler || typeof handler !== 'object') return
  const register = Reflect.get(handler, 'registerForEvents')
  const unregister = Reflect.get(handler, 'unregisterFromEvents')
  if (typeof register !== 'function' || typeof unregister !== 'function') return
  return {
    registerForEvents(tag, name) {
      register.call(handler, tag, name)
    },
    unregisterFromEvents(tag, name) {
      unregister.call(handler, tag, name)
    },
  }
}
