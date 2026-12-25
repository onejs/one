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
// a request opens with four words and a reply with as many, each before its text
const HEADER_WORDS = 4
const HEADER_UNITS = HEADER_WORDS * 2

function textBuffer(length: number) {
  const words = new Uint32Array(HEADER_WORDS + Math.ceil(length / 2))
  return {
    length,
    words,
    units: new Uint16Array(words.buffer),
    bytes: new Uint8Array(words.buffer),
  }
}

// for each text that fits: the core has read the request before it writes the reply
const shared = textBuffer(1024)

// utf-16 decoding would replace the unmatched surrogates a DOMString may hold
function decodeUnits(units: Uint16Array) {
  let text = ''
  for (let index = 0; index < units.length; index += 0x8000)
    text += String.fromCharCode(...units.subarray(index, index + 0x8000))
  return text
}

// answers with the field as the command leaves it, or undefined where it has none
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
  if (!core.domText) return undefined
  let buffer = value.length > shared.length ? textBuffer(value.length) : shared
  buffer.words[0] = flags
  buffer.words[1] = start
  buffer.words[2] = end
  buffer.words[3] = mode
  for (let index = 0; index < value.length; index++)
    buffer.units[HEADER_UNITS + index] = value.charCodeAt(index)
  const request = buffer.bytes.subarray(0, (HEADER_UNITS + value.length) * 2)
  const bytes = core.domText(instance.node, command, request, buffer.bytes)
  if (!bytes) return undefined
  const units = bytes / 2
  if (units > buffer.units.length) {
    buffer = textBuffer(units - HEADER_UNITS)
    core.domText(instance.node, TextCommand.read, empty, buffer.bytes)
  }
  const { words } = buffer
  const range = {
    start: words[1]!,
    end: words[2]!,
    direction: directions[words[3]!]!,
  }
  return {
    value: decodeUnits(buffer.units.subarray(HEADER_UNITS, units)),
    range,
    selection: words[0]! & TextFlag.selectable ? range : null,
  }
}

export function readDOMText(instance: PeachInstance) {
  return writeDOMText(instance, TextCommand.read)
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
