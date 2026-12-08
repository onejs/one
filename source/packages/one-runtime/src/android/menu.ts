import { ContainerKind, ContainerRecord } from '../ios/container-record'

type MenuSelection = {
  type: 'action' | 'toggle'
  id: string
  value: boolean
  sourceIndex: number
}
declare global {
  function __peachCall(
    op: 'showAndroidMenu',
    anchor: number,
    request: number,
    items: Uint8Array,
    gravity: number,
  ): string | null
  var peachAndroidMenuFinished: (
    request: number,
    type: MenuSelection['type'] | null,
    id: string | null,
    value: boolean,
    sourceIndex: number,
  ) => void
}

const pending = new Map<number, (selection: MenuSelection | null) => void>()
let nextRequest = 0

globalThis.peachAndroidMenuFinished = (request, type, id, value, sourceIndex) => {
  const resolve = pending.get(request)
  pending.delete(request)
  resolve?.(type !== null && id !== null ? { type, id, value, sourceIndex } : null)
}

function menuRecord(items: readonly object[]) {
  const record = new ContainerRecord(ContainerKind.androidMenu).count(items.length)
  for (const item of items) {
    const field = (name: string): unknown => Reflect.get(item, name)
    const text = (name: string) => {
      const value = field(name)
      return value == null ? undefined : String(value)
    }
    const flag = (name: string) => {
      const value = field(name)
      return value === true || value === 'true'
    }
    const color = (name: string) => {
      const value = field(name)
      return typeof value === 'number' ? value : undefined
    }
    const values = field('values')
    record
      .string(text('type'))
      .string(text('id'))
      .string(text('title'))
      .string(text('parentId'))
      .flag(flag('hidden'))
      .flag(flag('disabled'))
      .flag(flag('destructive'))
      .color(color('titleColor'))
      .string(text('image'))
      .color(color('imageColor'))
      .string(text('state'))
      .count(Array.isArray(values) ? values.length : 0)
    if (Array.isArray(values))
      for (const value of values) record.flag(value === true || value === 'true')
  }
  return record.bytes()
}

export function showAndroidMenu(node: number, items: readonly object[], gravity = 0) {
  const request = ++nextRequest
  const error = __peachCall('showAndroidMenu', node, request, menuRecord(items), gravity)
  if (error !== null) throw new Error(error)
  return new Promise<MenuSelection | null>((resolve) => pending.set(request, resolve))
}
