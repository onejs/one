// One's SwiftUI controls (container kind swiftUI) as a container record
// (native/core/containers/swift_ui_record.h): a header every control shares,
// its swiftStyle, then the control's props in the order its host's layout
// lists them. the host answers each control's layout from the same generator
// run that emits its reader

import {
  swiftStyleFields,
  type SwiftUIControlLayout,
  type SwiftUIProp,
  type SwiftUIPropType,
} from '../globals/swift-ui-fields'
import { ContainerKind, ContainerRecord } from './container-record'

export type SwiftUIOption = { key: string; label: string; disabled?: boolean }
export type SwiftUIRecordHeader = {
  control: string
  intrinsicHeight: boolean
  boundedHeight: boolean
  // a presentation's laid-out React content
  contentSize?: { width: number; height: number }
  accessibility?: { label?: string; hint?: string; value?: string; identifier?: string }
  accessibilityElementsHidden?: boolean
  // a DOM form control, which may change control as its type changes
  dom?: { replaced?: boolean; options?: readonly SwiftUIOption[] }
  swiftStyle?: unknown
}

function entry(value: object, key: string): unknown {
  return Object.hasOwn(value, key) ? Reflect.get(value, key) : undefined
}

function text(value: unknown) {
  return typeof value === 'string' ? value : undefined
}

function writeField(
  record: ContainerRecord,
  type: 'string' | 'boolean' | 'number' | 'color',
  value: unknown,
) {
  if (type === 'string') record.string(text(value))
  else if (type === 'boolean')
    record.optionalFlag(value == null ? undefined : Boolean(value))
  else if (type === 'number')
    record.optionalNumber(
      typeof value === 'number' || value == null ? value : Number(value),
    )
  else record.color(value)
}

// swift_ui_record.h RecordField: a string, a number, a flag or a list of flags
function writeRecordItem(record: ContainerRecord, item: unknown) {
  const fields =
    item && typeof item === 'object'
      ? Object.entries(item).filter(
          ([, value]) =>
            typeof value === 'string' ||
            typeof value === 'number' ||
            typeof value === 'boolean' ||
            (Array.isArray(value) && value.every((flag) => typeof flag === 'boolean')),
        )
      : []
  record.count(fields.length)
  for (const [key, value] of fields) {
    record.string(key)
    if (typeof value === 'string') record.number(0).string(value)
    else if (typeof value === 'number') record.number(1).number(value)
    else if (typeof value === 'boolean') record.number(2).flag(value)
    else if (Array.isArray(value)) {
      record.number(3).count(value.length)
      for (const flag of value) record.flag(flag === true)
    }
  }
}

function writeStyle(record: ContainerRecord, style: unknown) {
  if (!style || typeof style !== 'object') return record.flag(false)
  record.flag(true)
  for (const [name, type] of swiftStyleFields)
    writeField(record, type, entry(style, name))
  const css = entry(style, 'cssColors')
  const colors =
    css && typeof css === 'object'
      ? Object.entries(css).filter(
          (pair): pair is [string, string] => typeof pair[1] === 'string',
        )
      : []
  record.count(colors.length)
  for (const [field, source] of colors) record.string(field).string(source)
}

export function swiftUIRecord(
  layout: readonly SwiftUIProp[],
  header: SwiftUIRecordHeader,
  props: object,
) {
  const record = new ContainerRecord(ContainerKind.swiftUI)
    .string(header.control)
    .flag(header.intrinsicHeight)
    .flag(header.boundedHeight)
    .optionalNumber(header.contentSize?.width)
    .optionalNumber(header.contentSize?.height)
    .string(header.accessibility?.label)
    .string(header.accessibility?.hint)
    .string(header.accessibility?.value)
    .string(header.accessibility?.identifier)
    .flag(header.accessibilityElementsHidden)
    .flag(header.dom !== undefined)
    .flag(header.dom?.replaced)
  const options = header.dom?.options
  record.optionalNumber(options?.length)
  for (const option of options ?? [])
    record.string(option.key).string(option.label).flag(option.disabled)
  writeStyle(record, header.swiftStyle)
  for (const [name, type] of layout) {
    const value = entry(props, name)
    if (type !== 'strings' && type !== 'records') {
      writeField(record, type, value)
      continue
    }
    const items = Array.isArray(value) ? value : []
    record.count(items.length)
    for (const item of items)
      if (type === 'strings') record.string(String(item))
      else writeRecordItem(record, item)
  }
  return record.bytes()
}

const propTypeNames = new Set<string>([
  'string',
  'boolean',
  'number',
  'color',
  'strings',
  'records',
])
const isPropType = (value: unknown): value is SwiftUIPropType =>
  typeof value === 'string' && propTypeNames.has(value)

// a layout a host answered as json
export function parseSwiftUIControlLayout(value: unknown): SwiftUIControlLayout | null {
  if (!value || typeof value !== 'object') return null
  const fill = entry(value, 'fill')
  const commands = entry(value, 'commands')
  const props = entry(value, 'props')
  if (
    typeof fill !== 'boolean' ||
    !Array.isArray(commands) ||
    !commands.every((command) => typeof command === 'string') ||
    !Array.isArray(props)
  )
    return null
  const layout: SwiftUIProp[] = []
  for (const prop of props) {
    if (!Array.isArray(prop) || typeof prop[0] !== 'string' || !isPropType(prop[1]))
      return null
    layout.push([prop[0], prop[1]])
  }
  return { fill, commands, props: layout }
}
