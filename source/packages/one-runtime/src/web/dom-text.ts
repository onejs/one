import type { PeachInstance } from './react-client'

function textContent(instance: PeachInstance): string {
  const { children } = instance.props
  if (instance.dom?.tag === '#text' && typeof children === 'string') return children
  if (instance.dom?.tag === 'script') return ''
  return instance.children.map(textContent).join('')
}

export function domLabel(instance: PeachInstance): string {
  return textContent(instance)
    .replace(/[\t\n\f\r ]+/g, ' ')
    .trim()
}

export const TextCommand = {
  read: 0,
  configure: 1,
  value: 2,
  selection: 3,
  replace: 4,
  clear: 5,
} as const
export const TextFlag = { selectable: 1, multiline: 2, readOnly: 4, disabled: 8 } as const
export type SelectionMode = 'preserve' | 'select' | 'start' | 'end'
const directions = ['none', 'forward', 'backward'] as const
const modes = ['preserve', 'select', 'start', 'end'] as const
const empty = new Uint8Array()
const header = 16

export function writeDOMText(
  instance: PeachInstance,
  command: (typeof TextCommand)[keyof typeof TextCommand],
  value = '',
  flags = 0,
  start = 0,
  end = 0,
  mode = 0,
) {
  const { core } = instance.container
  if (!core.domText) return 0
  const request = new Uint8Array(header + value.length * 2)
  const words = new DataView(request.buffer)
  words.setUint32(0, flags, true)
  words.setUint32(4, start, true)
  words.setUint32(8, end, true)
  words.setUint32(12, mode, true)
  for (let index = 0; index < value.length; index++)
    words.setUint16(header + index * 2, value.charCodeAt(index), true)
  return core.domText(instance.node, command, request, empty)
}

export function readDOMText(instance: PeachInstance) {
  const { core } = instance.container
  if (!core.domText) return undefined
  let reply = new Uint8Array(128)
  const bytes = core.domText(instance.node, TextCommand.read, empty, reply)
  if (!bytes) return undefined
  if (bytes > reply.length) {
    reply = new Uint8Array(bytes)
    core.domText(instance.node, TextCommand.read, empty, reply)
  }
  const words = new DataView(reply.buffer)
  let value = ''
  // decoding by code units also preserves unmatched surrogates, as DOMString does
  for (let offset = header; offset < bytes; offset += 2)
    value += String.fromCharCode(words.getUint16(offset, true))
  const range = {
    start: words.getUint32(4, true),
    end: words.getUint32(8, true),
    direction: directions[words.getUint32(12, true)]!,
  }
  return {
    value,
    range,
    selection: words.getUint32(0, true) & TextFlag.selectable ? range : null,
  }
}

export function writeDOMSelection(
  instance: PeachInstance,
  start: number,
  end: number,
  direction?: string,
) {
  const field = readDOMText(instance)
  if (!field?.selection)
    throw new DOMException('The field does not support selection', 'InvalidStateError')
  const clampedEnd = Math.min(end >>> 0, field.value.length)
  const clampedStart = Math.min(start >>> 0, clampedEnd)
  const nextDirection =
    direction === 'forward' ? 'forward' : direction === 'backward' ? 'backward' : 'none'
  if (
    field.selection.start === clampedStart &&
    field.selection.end === clampedEnd &&
    field.selection.direction === nextDirection
  )
    return false
  writeDOMText(
    instance,
    TextCommand.selection,
    '',
    0,
    start,
    end,
    direction === 'forward' ? 1 : direction === 'backward' ? 2 : 0,
  )
  return true
}

export function replaceDOMText(
  instance: PeachInstance,
  value: string,
  start?: number,
  end?: number,
  mode?: SelectionMode,
) {
  const field = readDOMText(instance)
  if (!field?.selection)
    throw new DOMException('The field does not support selection', 'InvalidStateError')
  if (start !== undefined && end === undefined)
    throw new TypeError('Both selection offsets are required')
  const explicit = start !== undefined && end !== undefined
  if (
    !writeDOMText(
      instance,
      TextCommand.replace,
      String(value),
      0,
      start,
      end,
      explicit ? Math.max(0, modes.indexOf(mode ?? 'preserve')) : 4,
    )
  )
    throw new DOMException('Selection start exceeds end', 'IndexSizeError')
}
