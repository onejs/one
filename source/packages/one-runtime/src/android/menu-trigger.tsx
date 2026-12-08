import { useEffectEvent, useLayoutEffect, useRef } from 'react'
import { containerListeners, sendNativeContainer } from '../ios/container-events'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import { NativeView } from '../native/view'
import { observeHostChildren } from '../web/react-client'
import type { ViewProps as OneViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'

export function menuTriggerRecord(activation: number, triggerNode = 0) {
  return new ContainerRecord(ContainerKind.androidMenuTrigger)
    .number(triggerNode)
    .number(activation)
}

export function AndroidContextMenuTrigger({
  disabled,
  onOpen,
  style,
  ...props
}: OneViewProps & { disabled?: boolean; onOpen(node: number): void }) {
  const scope = useRef<PeachInstance>(null)
  const synchronize = useRef<() => void>(null)
  const enabled = useEffectEvent(() => !disabled)
  const open = useEffectEvent(onOpen)
  useLayoutEffect(() => {
    const instance = scope.current!
    const owner = instance.node
    const mounted = new Set<number>()
    const send = (triggerNode: number, activation: number) =>
      sendNativeContainer(
        owner,
        'menuTrigger',
        menuTriggerRecord(activation, triggerNode).bytes(),
      )
    const sync = () => {
      const next = new Set(enabled() ? instance.children.map((child) => child.node) : [])
      for (const trigger of mounted) {
        if (next.has(trigger)) continue
        send(trigger, 0)
        mounted.delete(trigger)
      }
      for (const trigger of next) {
        if (mounted.has(trigger)) continue
        send(trigger, 1)
        mounted.add(trigger)
      }
    }
    synchronize.current = sync
    const unsubscribe = observeHostChildren(instance, sync)
    containerListeners.set(owner, ({ event, payload }) => {
      if (
        event === 'open' &&
        typeof payload.trigger === 'number' &&
        mounted.has(payload.trigger)
      )
        open(payload.trigger)
    })
    return () => {
      synchronize.current = null
      unsubscribe()
      containerListeners.delete(owner)
      for (const trigger of mounted) send(trigger, 0)
    }
  }, [])
  useLayoutEffect(() => synchronize.current?.())
  return <NativeView {...props} ref={scope} style={[style, { display: 'contents' }]} />
}
