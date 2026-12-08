import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer, type ContainerEvent } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

type DOMHostProps = ViewProps & {
  entryId: string
  developmentURL?: string
  bootstrapState: string
  scrollEnabled?: boolean
} & Partial<
    Record<
      'onDocumentStart' | 'onMessage' | 'onLoad' | 'onError' | 'onProcessTerminated',
      (event: { nativeEvent: Record<string, unknown> }) => void
    >
  >

export const NativeDOMHost = forwardRef<PeachInstance, DOMHostProps>(
  function NativeDOMHost(
    {
      entryId,
      developmentURL,
      bootstrapState,
      scrollEnabled = true,
      onDocumentStart,
      onMessage,
      onLoad,
      onError,
      onProcessTerminated,
      ...viewProps
    },
    ref,
  ) {
    const host = useRef<PeachInstance>(null)
    const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
    useImperativeHandle(ref, () => host.current!)
    useLayoutEffect(() => {
      const node = host.current!.node
      return registerCommands(node, {
        post(message) {
          __peachCall('containerCommand', node, 'post', JSON.stringify({ message }))
        },
      })
    }, [])
    useLayoutEffect(() => {
      // dom_host_record.h
      controller.current?.send(
        new ContainerRecord(ContainerKind.domHost)
          .string(entryId)
          .string(developmentURL)
          .string(bootstrapState)
          .flag(scrollEnabled),
      )
    }, [entryId, developmentURL, bootstrapState, scrollEnabled])
    const events = { onDocumentStart, onMessage, onLoad, onError, onProcessTerminated }
    const onEvent = ({ event, payload }: ContainerEvent) => {
      switch (event) {
        case 'onDocumentStart':
        case 'onMessage':
        case 'onLoad':
        case 'onError':
        case 'onProcessTerminated':
          events[event]?.({ nativeEvent: payload })
      }
    }
    return (
      <NativeContainer
        {...viewProps}
        ref={host}
        kind="oneDOM"
        controller={controller}
        onEvent={onEvent}
      />
    )
  },
)
