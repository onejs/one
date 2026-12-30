import { forwardRef, useLayoutEffect, useRef } from 'react'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import { nativeCssColor } from '../ios/native-color'
import { NativeContainer, type ContainerEvent } from '../ios/native-container'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'

function toNativeColor(value: string | number): unknown {
  const rgba = typeof value === 'number' ? value : nativeCssColor(value)
  return rgba === undefined ? value : (rgba << 24) | (rgba >>> 8)
}

function nativeMaterialColors(value: unknown): unknown {
  if (!value || typeof value !== 'object') return value
  return Object.fromEntries(
    Object.entries(value).map(([role, item]) => [
      role,
      typeof item === 'string' || typeof item === 'number' ? toNativeColor(item) : item,
    ]),
  )
}

function nativeProps(value: unknown, key = ''): unknown {
  if (key === 'materialColorScheme' && value && typeof value === 'object') {
    return Object.fromEntries(
      Object.entries(value).map(([appearance, colors]) => [
        appearance,
        nativeMaterialColors(colors),
      ]),
    )
  }
  if (
    /(?:^color$|Color$|^tint$)/.test(key) &&
    (typeof value === 'string' || typeof value === 'number')
  ) {
    return toNativeColor(value)
  }
  if (Array.isArray(value)) return value.map((item) => nativeProps(item))
  if (value && typeof value === 'object') {
    return Object.fromEntries(
      Object.entries(value).map(([name, item]) => [name, nativeProps(item, name)]),
    )
  }
  return value
}

function writeProperties(record: ContainerRecord, properties: object) {
  const fields = Object.entries(properties).filter(
    ([, value]) =>
      value !== undefined && typeof value !== 'function' && typeof value !== 'symbol',
  )
  record.count(fields.length)
  for (const [name, value] of fields) {
    record.string(name)
    writeValue(record, value)
  }
}

function writeValue(record: ContainerRecord, value: unknown) {
  if (typeof value === 'boolean') record.number(1).flag(value)
  else if (typeof value === 'number' && Number.isFinite(value))
    record.number(2).number(value)
  else if (typeof value === 'string') record.number(3).string(value)
  else if (Array.isArray(value)) {
    record.number(4).count(value.length)
    for (const item of value) writeValue(record, item)
  } else if (value && typeof value === 'object') {
    record.number(5)
    writeProperties(record, value)
  } else record.number(0)
}

type EventListener = (event: { nativeEvent: ContainerEvent['payload'] }) => void

export const NativeComposeNode = forwardRef<
  PeachInstance,
  ViewProps & {
    nodeType: string
    composeStyle?: object
    intrinsicWidth?: boolean
    intrinsicHeight?: boolean
    materialColorScheme?: object
    onNativeComposeNodeContentSizeChange?(event: {
      nativeEvent: { width: number; height: number }
    }): void
  }
>(function NativeComposeNode({ children, style, pointerEvents, ...props }, ref) {
  const controller = useRef<{ send(spec: object): void }>(null)
  const listeners = useRef(new Map<string, EventListener>())
  useLayoutEffect(() => {
    const payload: Record<string, unknown> = {}
    listeners.current.clear()
    for (const [key, value] of Object.entries<unknown>(props)) {
      if (typeof value === 'function') {
        listeners.current.set(key, (event) => value(event))
      } else {
        payload[key] = nativeProps(value, key)
      }
    }
    const record = new ContainerRecord(ContainerKind.androidCompose)
    writeProperties(record, payload)
    controller.current?.send(record)
  })
  return (
    <NativeContainer
      ref={ref}
      kind="androidCompose"
      controller={controller}
      onEvent={({ event, payload }) =>
        listeners.current.get(event)?.({ nativeEvent: payload })
      }
      style={style}
      pointerEvents={pointerEvents}
    >
      {children}
    </NativeContainer>
  )
})
