import type { NativeHandleLeases } from '../../../one-v3/src/platform/nativeHandle.ios'

const handlers = new Map<number, (leases: NativeHandleLeases | null) => void>()

declare global {
  function __peachCall(op: 'nativeHandle', node: number, observing: 0 | 1): void
  var peachNativeHandleChanged: (node: string, leases: NativeHandleLeases | null) => void
}
globalThis.peachNativeHandleChanged = (node, leases) =>
  handlers.get(Number(node))?.(leases)

// the host reports leases on the node's named native objects after it mounts, and null
// once they are gone. nothing is registered while no component observes a node.
export function observeNativeHandle(
  node: number,
  changed: (leases: NativeHandleLeases | null) => void,
) {
  handlers.set(node, changed)
  __peachCall('nativeHandle', node, 1)
  return () => {
    handlers.delete(node)
    __peachCall('nativeHandle', node, 0)
  }
}
