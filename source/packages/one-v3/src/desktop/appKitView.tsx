import { sendNativeContainer } from '@one/runtime/ios/container-events'
import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeView } from '@one/runtime/native/view'
import { useLayoutEffect, useRef } from 'react'
import { callSDK } from '../platform/sdk/wire'
import type { AppKitViewProps } from './macControlTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

export function AppKitView({ view, ...props }: AppKitViewProps) {
  const ref = useRef<PeachInstance>(null)
  useLayoutEffect(() => {
    const node = ref.current!.node
    const id = Number(callSDK('OneMacViews', 0, undefined, [view]))
    sendNativeContainer(
      node,
      'appKitView',
      new ContainerRecord(ContainerKind.macAppKitView).number(id).bytes(),
    )
    return () =>
      sendNativeContainer(
        node,
        'appKitView',
        new ContainerRecord(ContainerKind.macAppKitView).number(0).bytes(),
      )
  }, [view])
  return <NativeView {...props} ref={ref} />
}
