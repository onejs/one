import { handleOf } from '../core/web/handle'
import { sameRecord } from './container-record'
import type { Commit } from '../web/commit'
import type {
  NativeContainerEvent,
  NativeContainerSpec,
  PeachNode,
} from '../web/coreContract'

export type ContainerEvent = NativeContainerEvent

export function sendNativeContainer(node: PeachNode, kind: string, spec: Uint8Array) {
  __peachCall('container', node, kind, spec)
}

export function sameContainerSpec(a: NativeContainerSpec, b?: NativeContainerSpec) {
  return (
    a.kind === b?.kind &&
    a.update?.model === b.update?.model &&
    sameRecord(a.payload, b.payload)
  )
}

export function containerSpecPayload(
  spec: NativeContainerSpec,
  previous?: NativeContainerSpec,
) {
  const { update } = spec
  return update &&
    (spec.kind !== previous?.kind || update.model !== previous.update?.model)
    ? update.full()
    : spec.payload
}

export function queueNativeContainer(
  txn: Pick<Commit, 'setNativeContainer'>,
  node: PeachNode,
  spec: NativeContainerSpec,
  previous?: NativeContainerSpec,
) {
  if (sameContainerSpec(spec, previous)) return
  txn.setNativeContainer(node, spec.kind, containerSpecPayload(spec, previous))
}

export function observeNativeContainer(node: PeachNode, spec: NativeContainerSpec) {
  containerListeners.set(node, spec.onEvent)
}

export function releaseNativeContainer(node: PeachNode) {
  containerListeners.delete(node)
}

export const containerListeners = new Map<
  number,
  (event: ContainerEvent) => boolean | void
>()

declare global {
  function __peachCall(
    op: 'container',
    node: PeachNode,
    kind: string,
    spec: Uint8Array,
  ): void
  var peachContainerEvent: (
    low: number,
    high: number,
    event: string,
    payload: string | Record<string, unknown>,
  ) => boolean | void
}
globalThis.peachContainerEvent = (low, high, event, payload) =>
  containerListeners.get(handleOf(low, high))?.({
    event,
    payload: typeof payload === 'string' ? JSON.parse(payload) : payload,
  })
