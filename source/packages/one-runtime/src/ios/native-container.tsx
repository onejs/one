import {
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  type ComponentProps,
  type ReactNode,
  type RefAttributes,
  type RefObject,
} from 'react'
import { nativeRef } from '../native/ref'
import { NativeViewHost } from '../native/view'
import {
  containerListeners,
  sendNativeContainer,
  type ContainerEvent,
} from './container-events'
import { type ContainerRecord, sameRecord } from './container-record'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'

export type { ContainerEvent } from './container-events'

// a box whose direct children a UIKit controller places (PeachContainer.h): stacks, tabs and
// presentations. the spec crosses once per change; events come back through one global.

type ContainerController = {
  send(record: ContainerRecord): void
}

type ContainerProps = {
  kind: string
  children?: ReactNode
  controller: RefObject<ContainerController | null>
  onEvent(event: ContainerEvent): void
  // UIKit shows it outside the page, in the keyboard's window: a tap inside keeps focus
  pressKeepsFocus?: boolean
}
type HostProps = Omit<ComponentProps<typeof NativeViewHost>, 'ref'> & ContainerProps
type Props = ViewProps & ContainerProps

const NativeContainerHost = forwardRef<PeachInstance, HostProps>(function NativeContainer(
  { kind, children, controller, onEvent, ...viewProps },
  ref,
) {
  const instance = useRef<PeachInstance>(null)
  const latest = useRef(onEvent)
  useLayoutEffect(() => {
    latest.current = onEvent
  })
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useImperativeHandle(controller, (): ContainerController => {
    let sent = new Uint8Array()
    return {
      send(spec) {
        if (!instance.current) return
        const next = spec.bytes()
        if (sameRecord(next, sent)) return
        sent = next
        sendNativeContainer(instance.current.node, kind, next)
      },
    }
  }, [kind])
  useLayoutEffect(() => {
    const node = instance.current!.node
    containerListeners.set(node, (event) => latest.current(event))
    return () => {
      containerListeners.delete(node)
    }
  }, [])
  return (
    <NativeViewHost {...viewProps} ref={instance}>
      {children}
    </NativeViewHost>
  )
})

export const NativeContainer: (props: Props & RefAttributes<PeachInstance>) => ReactNode =
  NativeContainerHost
export { NativeContainerHost }
