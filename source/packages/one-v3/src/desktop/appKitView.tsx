import { sendNativeContainer } from '@one/runtime/ios/container-events'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeView } from '@one/runtime/native/view'
import { useLayoutEffect, useRef } from 'react'
import { callSDK } from '../platform/sdk/wire'
import type { AppKitViewProps } from './macControlTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

export function AppKitView({ view, measureRevision, ...props }: AppKitViewProps) {
  const ref = useRef<PeachInstance>(null)
  const id = useRef(0)
  useLayoutEffect(() => {
    const node = ref.current!.node
    id.current = Number(callSDK('OneMacViews', 0, undefined, [view]))
    sendNativeContainer(
      node,
      'appKitView',
      new ContainerRecord(ContainerKind.macAppKitView).number(id.current).bytes(),
    )
    return () =>
      sendNativeContainer(
        node,
        'appKitView',
        new ContainerRecord(ContainerKind.macAppKitView).number(0).bytes(),
      )
  }, [view])
  // the id of the view the node already hosts measures it again
  useLayoutEffect(() => {
    if (measureRevision === undefined) return
    sendNativeContainer(
      ref.current!.node,
      'appKitView',
      new ContainerRecord(ContainerKind.macAppKitView).number(id.current).bytes(),
    )
  }, [measureRevision])
  return <NativeView {...props} ref={ref} leaf />
}
