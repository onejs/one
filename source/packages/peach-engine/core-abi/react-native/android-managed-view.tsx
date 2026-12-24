import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { findNodeHandle } from '@one/runtime/native/tags'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

export function androidManagedView(name: string, attributes: Record<string, unknown>) {
  const keys = Object.keys(attributes)
  return forwardRef<unknown, ViewProps>(function AndroidManagedView(props, ref) {
    const controller = useRef<{ send(spec: object): void }>(null)
    const host = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => host.current)
    useLayoutEffect(() => {
      const tag = findNodeHandle(host.current)
      if (tag == null) return
      const values: Record<string, unknown> = {}
      for (const key of keys) {
        const value: unknown = Reflect.get(props, key)
        if (value === undefined || typeof value === 'function') continue
        const descriptor = attributes[key]
        values[key] =
          descriptor &&
          typeof descriptor === 'object' &&
          'process' in descriptor &&
          typeof descriptor.process === 'function'
            ? descriptor.process(value)
            : value
      }
      controller.current?.send(
        new ContainerRecord(ContainerKind.androidKotlinSource)
          .string('react-native')
          .string(name)
          .string(String(tag))
          .string(JSON.stringify(values)),
      )
    })
    // the host hands children to a view group manager, which may show them in its own window
    return (
      <NativeContainer
        {...props}
        ref={host}
        controller={controller}
        kind="androidKotlinSource"
        onEvent={({ event, payload }) => {
          const listener: unknown = Reflect.get(props, event.replace(/^top/, 'on'))
          if (typeof listener === 'function') listener({ nativeEvent: payload })
        }}
      />
    )
  })
}
