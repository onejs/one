import type { PeachEvent, PeachNode } from '../web/coreContract'
const handlers = new Map<PeachNode, Set<(event: PeachEvent) => void>>()
export const nodeEvents = {
  subscribe(node: PeachNode, _kind: number, handler: (event: PeachEvent) => void) {
    const listeners = handlers.get(node) ?? new Set<(event: PeachEvent) => void>()
    handlers.set(node, listeners)
    listeners.add(handler)
    return () => {
      listeners.delete(handler)
      if (!listeners.size && handlers.get(node) === listeners) handlers.delete(node)
    }
  },
}

export function dispatchNativeNodeEvents(events: PeachEvent[]): PeachEvent[] {
  for (const event of events)
    handlers.get(event.node)?.forEach((handler) => handler(event))
  return events
}
