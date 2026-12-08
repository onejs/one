import type {
  DesktopEvents,
  LinuxDesktopEvent,
  LinuxDesktopSubscriber,
} from '../../../one-v3/src/desktop/linuxEventTypes'
const subscriptions: {
  [Name in keyof DesktopEvents]: Map<string, Set<(value: DesktopEvents[Name]) => void>>
} = {
  linuxMenuSelected: new Map(),
  linuxFilesDropped: new Map(),
  terminalInput: new Map(),
  terminalViewport: new Map(),
}

declare global {
  var peachLinuxDesktopEvent: (...event: LinuxDesktopEvent) => void
}

globalThis.peachLinuxDesktopEvent = <Name extends keyof DesktopEvents>(
  node: string,
  name: Name,
  value: DesktopEvents[Name],
) => {
  const listeners = subscriptions[name].get(node)
  if (listeners) for (const receive of [...listeners]) receive(value)
}

export const onLinuxDesktopEvent: LinuxDesktopSubscriber = (node, name, receive) => {
  const key = node.toString()
  const byNode = subscriptions[name]
  let listeners = byNode.get(key)
  if (!listeners) byNode.set(key, (listeners = new Set()))
  listeners.add(receive)
  return () => {
    listeners.delete(receive)
    if (!listeners.size) byNode.delete(key)
  }
}
