import type { Field, RecordStruct, Schema } from './container-schema'

// a native container's configuration as a control record
// (native/core/containers/container_record.h): a kind and a field count, the
// f64 fields, then a utf-8 tail. a host writes its fields in the order the
// container's reader reads them; a string is a field holding its byte length
// in the tail, or -1 when absent

export const ContainerKind = {
  tabs: 0x200,
  splitView: 0x201,
  contextMenu: 0x202,
  nativeMenu: 0x203,
  nativeSheet: 0x204,
  toolbarEntry: 0x205,
  desktopPresentation: 0x206,
  iframe: 0x207,
  androidMenuTrigger: 0x208,
  androidProgressBar: 0x209,
  androidRefresh: 0x20a,
  androidKeyboardGestureArea: 0x20b,
  androidVideo: 0x20c,
  androidWebView: 0x20d,
  androidDOMPresentation: 0x20e,
  androidSheet: 0x20f,
  androidSwipeRow: 0x210,
  // kind ranges: apple hosts 0x211-0x23f, generated SwiftUI controls
  // 0x240-0x24f, mac app kinds 0x250-0x25f, android and linux from 0x260
  stack: 0x211,
  swipeActions: 0x212,
  refreshControl: 0x213,
  scrollScope: 0x214,
  keyboardView: 0x216,
  inputAccessory: 0x217,
  pictureInPicture: 0x218,
  tooltip: 0x219,
  pager: 0x21a,
  camera: 0x21b,
  mask: 0x21c,
  blur: 0x21d,
  edgeFade: 0x21e,
  video: 0x21f,
  zoomMarker: 0x220,
  reservedRegions: 0x221,
  textControl: 0x223,
  popover: 0x224,
  tableList: 0x225,
  swiftHost: 0x226,
  swiftUI: 0x240,
  macStack: 0x250,
  macSearchCommand: 0x251,
  macTabs: 0x252,
  macSplit: 0x253,
  macGlass: 0x254,
  macControl: 0x255,
  macTableList: 0x256,
  macAppKitView: 0x257,
  androidTabs: 0x260,
  androidKotlinSource: 0x261,
  androidDateInput: 0x262,
  androidSelect: 0x263,
  androidToolbar: 0x264,
  androidMenu: 0x265,
  androidCompose: 0x266,
  androidMap: 0x267,
  androidRangeInput: 0x268,
  androidCheckable: 0x269,
} as const

// container_record.h BarImage
export type BarImage = {
  type: 'symbol' | 'image' | 'xcasset'
  name: string
  scale?: number
  renderingMode?: string
}
const BAR_IMAGE_TYPES = ['symbol', 'image', 'xcasset'] as const

// menu_record.h MenuElement: an action, or a menu of children
type MenuShared = {
  title: string
  subtitle?: string
  identifier?: string
  discoverabilityTitle?: string
  image?: BarImage
}
export type MenuAction = MenuShared & {
  state?: string
  disabled?: boolean
  destructive?: boolean
  hidden?: boolean
  keepsMenuPresented?: boolean
}
export type MenuTree = MenuShared & {
  children: readonly MenuElement[]
  singleSelection?: boolean
  displayAsPalette?: boolean
  displayInline?: boolean
  destructive?: boolean
  preferredSize?: 'automatic' | 'small' | 'medium' | 'large'
}
export type MenuElement = MenuAction | MenuTree
const MENU_STATES = ['off', 'on', 'mixed'] as const
const MENU_SIZES = ['automatic', 'small', 'medium', 'large'] as const

// bar_item_record.h BarTextStyle and BarBadge, with colors already processed
type BarFont = {
  fontFamily?: string
  fontSize?: number
  fontWeight?: string | number
}
export type BarTextStyle = BarFont & { color?: unknown; className?: string }
export type BarBadge = BarFont & {
  value?: string
  backgroundColor?: unknown
  color?: unknown
}

// a css font weight as UIKit takes it: 100 to 900
export function fontWeight(weight: string | number | undefined) {
  if (weight === undefined) return undefined
  return weight === 'normal' ? 400 : weight === 'bold' ? 700 : Number(weight)
}

export function sameRecord(a: Uint8Array, b: Uint8Array) {
  if (a.length !== b.length) return false
  for (let index = 0; index < a.length; index++) if (a[index] !== b[index]) return false
  return true
}

const encoder = new TextEncoder()

function isObject(value: unknown): value is object {
  return typeof value === 'object' && value !== null
}
function isBarImage(value: unknown): value is BarImage {
  return (
    isObject(value) &&
    'type' in value &&
    'name' in value &&
    typeof value.name === 'string'
  )
}
function isMenu(value: unknown): value is MenuElement {
  return isObject(value) && 'title' in value && typeof value.title === 'string'
}

export class ContainerRecord {
  private readonly fields: number[] = []
  private readonly strings: Uint8Array[] = []
  private textBytes = 0

  constructor(private readonly kind: number) {}

  number(value: number) {
    this.fields.push(value)
    return this
  }
  optionalNumber(value: number | null | undefined) {
    return this.number(value ?? NaN)
  }
  flag(value: boolean | undefined) {
    return this.number(value ? 1 : 0)
  }
  optionalFlag(value: boolean | null | undefined) {
    return this.number(value == null ? NaN : value ? 1 : 0)
  }
  // the index of a name in its table, or 0 (the default) when absent or unknown
  choice<T extends string>(values: readonly T[], value: T | null | undefined) {
    return this.number(value == null ? 0 : Math.max(0, values.indexOf(value)))
  }
  count(value: number) {
    return this.number(value)
  }
  string(value: string | null | undefined) {
    if (value == null) return this.number(-1)
    const bytes = encoder.encode(value)
    this.strings.push(bytes)
    this.textBytes += bytes.length
    return this.number(bytes.length)
  }
  barImage(image: BarImage | undefined) {
    if (!image) return this.number(NaN)
    return this.choice(BAR_IMAGE_TYPES, image.type)
      .string(image.name)
      .number(image.scale ?? 1)
      .string(image.renderingMode)
  }
  menu(element: MenuElement): this {
    const menu = 'children' in element
    this.flag(menu)
      .string(element.title)
      .string(element.subtitle)
      .string(element.identifier)
      .string(element.discoverabilityTitle)
      .barImage(element.image)
    if (!menu)
      return this.choice(MENU_STATES, element.state).number(
        (element.disabled ? 1 : 0) |
          (element.destructive ? 2 : 0) |
          (element.hidden ? 4 : 0) |
          (element.keepsMenuPresented ? 8 : 0),
      )
    this.number(
      (element.singleSelection ? 1 : 0) |
        (element.displayAsPalette ? 2 : 0) |
        (element.displayInline ? 4 : 0) |
        (element.destructive ? 8 : 0),
    )
      .choice(MENU_SIZES, element.preferredSize)
      .count(element.children.length)
    for (const child of element.children) this.menu(child)
    return this
  }
  barTextStyle(style: BarTextStyle | undefined) {
    if (!style) return this.flag(false)
    return this.flag(true).color(style.color).barFont(style).string(style.className)
  }
  barBadge(badge: BarBadge | undefined) {
    if (!badge) return this.flag(false)
    return this.flag(true)
      .string(badge.value)
      .color(badge.backgroundColor)
      .color(badge.color)
      .barFont(badge)
  }
  private barFont(font: BarFont) {
    return this.string(font.fontFamily)
      .optionalNumber(font.fontSize)
      .optionalNumber(fontWeight(font.fontWeight))
  }
  // a color as processColor answers it: 0xAARRGGBB, or { semantic: names }
  color(value: unknown) {
    if (value == null) return this.number(NaN)
    if (typeof value === 'number') return this.number(value >>> 0)
    if (
      typeof value === 'object' &&
      'semantic' in value &&
      Array.isArray(value.semantic) &&
      value.semantic.every((name) => typeof name === 'string')
    )
      return this.number(-2).string(value.semantic.join(' '))
    throw new Error(`unrecognized processed color ${String(value)}`)
  }

  // a value in its declared shape (container-schema.ts), field by field
  write<V>(schema: Schema<V>, value: V) {
    return this.struct(schema, value)
  }
  private struct(schema: RecordStruct, value: unknown): this {
    if (typeof value !== 'object' || value === null)
      throw new Error(`${schema.name} needs an object`)
    const tag = schema.tag
    const cases = tag?.cases[String(Reflect.get(value, 'type'))]
    if (tag) {
      if (!cases)
        throw new Error(`${schema.name} has no case ${Reflect.get(value, 'type')}`)
      this.number(tag.values.indexOf(String(Reflect.get(value, 'type'))))
    }
    for (const [key, field] of Object.entries(schema.fields))
      this.field(field, Reflect.get(value, key))
    for (const [key, field] of Object.entries(cases ?? {}))
      this.field(field, Reflect.get(value, key))
    return this
  }
  private field(field: Field, value: unknown) {
    switch (field.kind) {
      case 'string':
        if (value != null && typeof value !== 'string')
          throw new Error(`not a string: ${value}`)
        return this.string(value)
      case 'number':
        if (typeof value !== 'number') throw new Error(`not a number: ${value}`)
        return this.number(value)
      case 'optionalNumber':
        if (value != null && typeof value !== 'number')
          throw new Error(`not a number: ${value}`)
        return this.optionalNumber(value)
      case 'flag':
        return this.flag(value === undefined ? field.fallback : value === true)
      case 'optionalFlag':
        return this.optionalFlag(value == null ? undefined : value === true)
      case 'color':
        return this.color(value)
      case 'barImage':
        return this.barImage(isBarImage(value) ? value : undefined)
      case 'barTextStyle':
        return this.barTextStyle(isObject(value) ? value : undefined)
      case 'barBadge':
        return this.barBadge(isObject(value) ? value : undefined)
      case 'menu':
        if (!isMenu(value)) throw new Error('not a menu element')
        return this.menu(value)
      case 'choice':
        return this.choice(field.values, typeof value === 'string' ? value : undefined)
      case 'struct':
        if (!field.optional) return this.struct(field.struct, value)
        this.flag(value != null)
        return value == null ? this : this.struct(field.struct, value)
      case 'list':
        if (!Array.isArray(value)) {
          if (field.optional && value == null) return this.number(-1)
          throw new Error('not a list')
        }
        this.count(value.length)
        for (const item of value) this.field(field.of, item)
        return this
    }
  }

  bytes() {
    const out = new Uint8Array(8 + this.fields.length * 8 + this.textBytes)
    const view = new DataView(out.buffer)
    view.setUint32(0, this.kind, true)
    view.setUint32(4, this.fields.length, true)
    let at = 8
    for (const value of this.fields) {
      view.setFloat64(at, value, true)
      at += 8
    }
    for (const bytes of this.strings) {
      out.set(bytes, at)
      at += bytes.length
    }
    return out
  }
}
