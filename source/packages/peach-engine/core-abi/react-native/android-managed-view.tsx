import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { findNodeHandle } from '@one/runtime/native/tags'
import { View, type ViewProps } from '@one/runtime/react-native/View'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef } from 'react'

export function androidManagedView(name: string, attributes: Record<string, unknown>) {
  const keys = Object.keys(attributes)
  return forwardRef<unknown, ViewProps>(function AndroidManagedView(props, ref) {
    const controller = useRef<{ send(spec: object): void }>(null)
    const host = useRef<unknown>(null)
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
    return (
      <View {...props} ref={host}>
        <NativeContainer
          controller={controller}
          kind="androidKotlinSource"
          style={{ position: 'absolute', top: 0, left: 0, right: 0, bottom: 0 }}
          onEvent={({ event, payload }) => {
            const listener: unknown = Reflect.get(props, event.replace(/^top/, 'on'))
            if (typeof listener === 'function') listener({ nativeEvent: payload })
          }}
        />
        {props.children}
      </View>
    )
  })
}
