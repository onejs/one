import { dispatchNativeCommand } from '@one/runtime/native/commands'
import { findNodeHandle, instanceForTag } from '@one/runtime/native/tags'
import { findHostInstance, PeachInstance } from '@one/runtime/web/react-client'
export { findNodeHandle, instanceForTag } from '@one/runtime/native/tags'

import { resolvedValueStyle } from '@one/runtime/value/client'
import { styleRecord } from '@one/runtime/web/client'
import { StyleUnit } from '@one/runtime/web/coreContract'
import type { ReactNode } from 'react'

declare global {
  var __peachAnimatedStyle: (tag: number, fields: number[]) => ArrayBuffer | null
}

globalThis.__peachAnimatedStyle = (tag, fields) => {
  const instance = instanceForTag(tag)
  if (!instance) return null
  const entries = resolvedValueStyle(instance.props.style).filter((entry) =>
    fields.includes(entry.field),
  )
  const present = new Set(entries.map((entry) => entry.field))
  for (const field of fields)
    if (!present.has(field))
      entries.push({ field, unit: StyleUnit.unset, value: [0, 0, 0, 0] })
  return new Uint8Array(styleRecord(entries)).buffer
}

export function renderElement({ rootTag }: { element: ReactNode; rootTag: number }) {
  throw new Error(`native root is missing: ${rootTag}`)
}

export function findHostInstance_DEPRECATED(component: unknown): PeachInstance | null {
  return component instanceof PeachInstance ? component : findHostInstance(component)
}

export function dispatchCommand(component: unknown, command: string, args: unknown[]) {
  const tag = findNodeHandle(component)
  const instance = tag === null ? null : instanceForTag(tag)
  if (instance) dispatchNativeCommand(instance.node, command, args)
}

export function sendAccessibilityEvent(component: unknown, event: string) {
  const tag = findNodeHandle(component)
  const instance = tag === null ? null : instanceForTag(tag)
  if (instance) __peachCall('accessibilityEvent', instance.node, event)
}

export function getPublicInstanceFromInternalInstanceHandle(handle: unknown) {
  if (!handle || typeof handle !== 'object') return null
  const instance: unknown = Reflect.get(handle, 'stateNode')
  return instance instanceof PeachInstance ? instance : null
}

export function getNodeFromInternalInstanceHandle(handle: unknown) {
  return getPublicInstanceFromInternalInstanceHandle(handle)?.node ?? null
}
