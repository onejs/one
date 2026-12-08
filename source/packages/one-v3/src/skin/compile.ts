import { unitless } from '../style/unitless'
import type {
  Anchor,
  CSSValue,
  Frame,
  Layer,
  Point,
  Skin,
  SkinDefinition,
  SkinFont,
  SkinLayer,
  SkinPart,
  SkinRole,
  SkinSheet,
  SkinStyle,
  Sprite,
  StateValue,
} from './types'

// a skin compiles once to a stylesheet keyed by skin and role, so every
// platform's cascade draws it and swapping skins swaps class names

type Declarations = Map<string, Map<string, string>>

const pseudo: Record<string, string> = {
  hover: ':hover',
  active: ':active',
  focus: ':focus',
  // the web reads the modality tracker's attribute (ui/primitives/inputModality.ts),
  // which skips safari's ring after a tap; the native core matches by modality
  'focus-visible':
    process.env.VITE_NATIVE === '1' ? ':focus-visible' : '[data-focus-visible]',
  'focus-within': ':focus-within',
}

const slug = (name: string) => name.replace(/[^a-zA-Z0-9_-]+/g, '-')
const kebab = (property: string) =>
  property.startsWith('--')
    ? property
    : property.replace(/[A-Z]/g, (letter) => `-${letter.toLowerCase()}`)
const px = (value: number) => `${+value.toFixed(3)}px`

// a number is a length in sheet pixels, so it scales with the skin like its images
function cssValue(property: string, value: CSSValue, scale: number) {
  return typeof value === 'number' && value !== 0 && !unitless.has(property)
    ? px(value * scale)
    : String(value)
}

type Scheme = 'light' | 'dark'

function splitScheme(state: string): { scheme?: Scheme; state: string } {
  if (state === 'default') return { state }
  let scheme: Scheme | undefined
  const parts: string[] = []
  for (const part of state.split(':')) {
    if (part === 'dark' || part === 'light') {
      if (scheme && scheme !== part)
        throw new Error(`skin state "${state}" mixes light and dark`)
      scheme = part
    } else {
      parts.push(part)
    }
  }
  return { scheme, state: parts.length ? parts.join(':') : 'default' }
}

// `checked:hover` on `.c` becomes `.c[data-checked]:hover`; pseudo-classes go
// last so the selector stays valid
function stateSelector(state: string) {
  const { state: inner } = splitScheme(state)
  if (inner === 'default') return ''
  let attributes = ''
  let classes = ''
  for (const part of inner.split(':')) {
    if (pseudo[part]) classes += pseudo[part]
    else {
      const [name, value] = part.split('=')
      if (!name || !/^[a-z][a-z0-9-]*$/.test(name))
        throw new Error(`skin state "${state}" has an invalid name`)
      attributes += value === undefined ? `[data-${name}]` : `[data-${name}="${value}"]`
    }
  }
  return attributes + classes
}

function isStateMap<T>(
  value: StateValue<T>,
): value is { default?: T; [state: string]: T | undefined } {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function eachState<T>(value: StateValue<T>, visit: (state: string, value: T) => void) {
  if (!isStateMap(value)) return visit('default', value)
  for (const [state, entry] of Object.entries(value))
    if (entry !== undefined) visit(state, entry)
}

function set(into: Declarations, state: string, property: string, value: string) {
  let block = into.get(state)
  if (!block) into.set(state, (block = new Map()))
  block.set(property, value)
}

function sheetOf(skin: SkinDefinition, name: string): SkinSheet {
  const sheet = skin.sheets?.[name]
  if (!sheet) throw new Error(`skin "${skin.name}" has no sheet "${name}"`)
  return sheet
}

function addStyle(into: Declarations, style: SkinStyle, scale: number) {
  for (const [property, value] of Object.entries(style))
    if (value !== undefined)
      eachState(value, (state, entry) =>
        set(into, state, kebab(property), cssValue(property, entry, scale)),
      )
}

function addSheetImage(into: Declarations, sheet: SkinSheet, scale: number) {
  set(into, 'default', 'background-image', `url("${sheet.src}")`)
  set(into, 'default', 'background-repeat', 'no-repeat')
  set(
    into,
    'default',
    'background-size',
    `${px(sheet.width * scale)} ${px(sheet.height * scale)}`,
  )
  if (sheet.rendering !== 'auto') set(into, 'default', 'image-rendering', 'pixelated')
}

function addSprite(
  into: Declarations,
  skin: SkinDefinition,
  sprite: Sprite,
  scale: number,
) {
  set(into, 'default', 'background-repeat', 'no-repeat')
  set(into, 'default', 'width', px(sprite.size[0] * scale))
  set(into, 'default', 'height', px(sprite.size[1] * scale))
  let smooth = false
  eachState(sprite.sheet, (state, name) => {
    const sheet = sheetOf(skin, name)
    if (sheet.rendering === 'auto') smooth = true
    set(into, state, 'background-image', `url("${sheet.src}")`)
    set(
      into,
      state,
      'background-size',
      `${px(sheet.width * scale)} ${px(sheet.height * scale)}`,
    )
  })
  if (!smooth) set(into, 'default', 'image-rendering', 'pixelated')
  eachState<Point>(sprite.at, (state, [x, y]) =>
    set(into, state, 'background-position', `${px(-x * scale)} ${px(-y * scale)}`),
  )
}

function addFrame(into: Declarations, skin: SkinDefinition, frame: Frame, scale: number) {
  const width = (frame.width ?? frame.slice).map((edge) => px(edge * scale)).join(' ')
  set(into, 'default', 'border-style', 'solid')
  set(into, 'default', 'border-color', 'transparent')
  set(into, 'default', 'border-width', width)
  let smooth = false
  eachState(frame.sheet, (state, name) => {
    const sheet = sheetOf(skin, name)
    if (sheet.rendering === 'auto') smooth = true
    set(
      into,
      state,
      'border-image',
      `url("${sheet.src}") ${frame.slice.join(' ')}${frame.fill ? ' fill' : ''} / ${width} / 0 ${frame.repeat ?? 'stretch'}`,
    )
  })
  if (!smooth) set(into, 'default', 'image-rendering', 'pixelated')
}

const anchors: Record<Anchor, (x: string, y: string) => [string, string][]> = {
  fill: (x, y) => [
    ['top', y],
    ['right', x],
    ['bottom', y],
    ['left', x],
  ],
  'top-left': (x, y) => [
    ['top', y],
    ['left', x],
  ],
  top: (x, y) => [
    ['top', y],
    ['left', `calc(50% + ${x})`],
    ['transform', 'translate(-50%, 0)'],
  ],
  'top-right': (x, y) => [
    ['top', y],
    ['right', x],
  ],
  right: (x, y) => [
    ['top', `calc(50% + ${y})`],
    ['right', x],
    ['transform', 'translate(0, -50%)'],
  ],
  'bottom-right': (x, y) => [
    ['bottom', y],
    ['right', x],
  ],
  bottom: (x, y) => [
    ['bottom', y],
    ['left', `calc(50% + ${x})`],
    ['transform', 'translate(-50%, 0)'],
  ],
  'bottom-left': (x, y) => [
    ['bottom', y],
    ['left', x],
  ],
  left: (x, y) => [
    ['top', `calc(50% + ${y})`],
    ['left', x],
    ['transform', 'translate(0, -50%)'],
  ],
  center: (x, y) => [
    ['top', `calc(50% + ${y})`],
    ['left', `calc(50% + ${x})`],
    ['transform', 'translate(-50%, -50%)'],
  ],
}

function layerDeclarations(skin: SkinDefinition, layer: Layer, scale: number) {
  const into: Declarations = new Map()
  set(into, 'default', 'position', 'absolute')
  set(into, 'default', 'pointer-events', 'none')
  if (layer.slot === 'underlay') set(into, 'default', 'z-index', '-1')
  const [x, y] = layer.offset ?? [0, 0]
  for (const [property, value] of anchors[layer.anchor ?? 'fill'](
    px(x * scale),
    px(y * scale),
  ))
    set(into, 'default', property, value)
  if (layer.size) {
    set(into, 'default', 'width', px(layer.size[0] * scale))
    set(into, 'default', 'height', px(layer.size[1] * scale))
  }
  if (layer.sprite) addSprite(into, skin, layer.sprite, scale)
  if (layer.frame) addFrame(into, skin, layer.frame, scale)
  if (layer.style) addStyle(into, layer.style, scale)
  return into
}

function partDeclarations(skin: SkinDefinition, part: SkinPart, scale: number) {
  const into: Declarations = new Map()
  if (part.sprite) addSprite(into, skin, part.sprite, scale)
  if (part.strip) {
    set(into, 'default', 'background-repeat', 'no-repeat')
    set(into, 'default', 'width', px(part.strip.size[0] * scale))
    set(into, 'default', 'height', px(part.strip.size[1] * scale))
    let smooth = false
    eachState(part.strip.sheet, (state, name) => {
      const sheet = sheetOf(skin, name)
      if (sheet.rendering === 'auto') smooth = true
      set(into, state, 'background-image', `url("${sheet.src}")`)
      set(
        into,
        state,
        'background-size',
        `${px(sheet.width * scale)} ${px(sheet.height * scale)}`,
      )
    })
    if (!smooth) set(into, 'default', 'image-rendering', 'pixelated')
  }
  if (part.frame) addFrame(into, skin, part.frame, scale)
  if (part.shape) set(into, 'default', 'clip-path', part.shape)
  if (part.style) addStyle(into, part.style, scale)
  // layers are absolute and underlays sit beneath the content, inside the part
  if (part.layers?.length) {
    const base = into.get('default')
    if (!base?.has('position')) set(into, 'default', 'position', 'relative')
    if (part.layers.some((layer) => layer.slot === 'underlay'))
      set(into, 'default', 'isolation', 'isolate')
  }
  return into
}

function rules(selector: (state: string) => string, declarations: Declarations) {
  // unscoped first, then color-scheme overrides; within each group sort default
  // first, then single states, then combined ones, so a combination wins over
  // each of its parts at equal specificity
  const groups: Record<'base' | Scheme, [string, Map<string, string>][]> = {
    base: [],
    light: [],
    dark: [],
  }
  for (const entry of declarations) {
    const { scheme, state } = splitScheme(entry[0])
    groups[scheme ?? 'base'].push([state, entry[1]])
  }
  const emit = (entries: [string, Map<string, string>][]) =>
    entries
      .sort(
        ([a], [b]) =>
          (a === 'default' ? 0 : a.split(':').length) -
          (b === 'default' ? 0 : b.split(':').length),
      )
      .map(([state, block]) => {
        const rule = `${selector(state)}{${[...block].map(([property, value]) => `${property}:${value}`).join(';')}}`
        // a touch screen leaves :hover on whatever was tapped last, so a hover
        // look is for a pointer that hovers, as in style()
        return state.split(':').includes('hover')
          ? `@media (hover: hover){${rule}}`
          : rule
      })
      .join('')
  // `starting` is the value a part enters from, as in style(): its rules go in
  // @starting-style, after every state so they win while the part appears
  const staged = (entries: [string, Map<string, string>][]) => {
    const now: [string, Map<string, string>][] = []
    const from: [string, Map<string, string>][] = []
    for (const [state, block] of entries) {
      const parts = state.split(':')
      if (!parts.includes('starting')) now.push([state, block])
      else
        from.push([
          parts.filter((part) => part !== 'starting').join(':') || 'default',
          block,
        ])
    }
    return from.length ? `${emit(now)}@starting-style{${emit(from)}}` : emit(now)
  }
  let out = staged(groups.base)
  if (groups.light.length)
    out += `@media (prefers-color-scheme: light){${staged(groups.light)}}`
  if (groups.dark.length)
    out += `@media (prefers-color-scheme: dark){${staged(groups.dark)}}`
  return out
}

export function defineSkin(definition: SkinDefinition): Skin {
  const id = slug(definition.name)
  const scale = definition.scale ?? 1
  const roles = new Map<string, SkinRole>()
  const sounds = new Map(Object.entries(definition.sounds ?? {}))
  for (const [name, { src, volume }] of sounds)
    if (
      !src ||
      (volume !== undefined && (!Number.isFinite(volume) || volume < 0 || volume > 1))
    )
      throw new Error(`skin "${definition.name}" has an invalid sound "${name}"`)
  let css = ''
  for (const [role, part] of Object.entries(definition.parts)) {
    const className = `os-${id}-${slug(role)}`
    // a skin's class twice outranks the app's own single-class rules; a theme's
    // rules carry no specificity, so the app's rules win over them
    const own =
      definition.layer === 'theme'
        ? (state: string) => `:where(.${className}${stateSelector(state)})`
        : (state: string) => `.${className}.${className}${stateSelector(state)}`
    css += rules(own, partDeclarations(definition, part, scale))
    const underlays: SkinLayer[] = []
    const overlays: SkinLayer[] = []
    part.layers?.forEach((layer, index) => {
      const layerClass = `${className}-l${index}`
      ;(layer.slot === 'underlay' ? underlays : overlays).push({
        className: layerClass,
        shader: layer.shader,
      })
      css += rules(
        (state) => `${own(state)}>.${layerClass}`,
        layerDeclarations(definition, layer, scale),
      )
    })
    let motion
    if (part.motion !== undefined) {
      const profiles = definition.motion
      if (!profiles || !Object.hasOwn(profiles, part.motion))
        throw new Error(
          `skin "${definition.name}" has no motion profile "${part.motion}"`,
        )
      motion = profiles[part.motion]
    }
    const cues = part.cues?.map(({ on, sound, haptic }) => {
      if (sound === undefined) return { on, haptic }
      const source = sounds.get(sound)
      if (!source) throw new Error(`skin "${definition.name}" has no sound "${sound}"`)
      return { on, sound: source, haptic }
    })
    roles.set(role, { className, underlays, overlays, strip: part.strip, motion, cues })
  }
  const fonts = new Map<string, SkinFont>()
  for (const [name, font] of Object.entries(definition.fonts ?? {})) {
    const className = `os-${id}-font-${slug(name)}`
    const into: Declarations = new Map()
    addSheetImage(into, sheetOf(definition, font.sheet), scale)
    set(into, 'default', 'display', 'inline-block')
    set(into, 'default', 'width', px(font.size[0] * scale))
    set(into, 'default', 'height', px(font.size[1] * scale))
    const cells = new Map<string, number>()
    const [originX, originY] = font.origin ?? [0, 0]
    let next = 0
    font.rows.forEach((row, rowIndex) =>
      [...row].forEach((character, column) => {
        const glyph = next++
        const key = font.caseless ? character.toLowerCase() : character
        cells.set(key, glyph)
        set(
          into,
          `glyph=${glyph}`,
          'background-position',
          `${px(-(originX + column * font.size[0]) * scale)} ${px(-(originY + rowIndex * font.size[1]) * scale)}`,
        )
      }),
    )
    const fallback = cells.get(font.fallback ?? ' ') ?? 0
    css += rules((state) => `.${className}${stateSelector(state)}`, into)
    fonts.set(name, {
      className,
      glyph: (character) =>
        cells.get(font.caseless ? character.toLowerCase() : character) ?? fallback,
    })
  }
  return { ...definition, id, css, roles, fonts }
}

// read a strip's numeric target from the part's state (booleans map to 0/1)
export function stripValueOf(role: SkinRole, state: unknown): number | undefined {
  const strip = role.strip
  if (!strip || typeof state !== 'object' || state === null) return undefined
  const raw: unknown = Reflect.get(state, strip.value)
  const value = Array.isArray(raw) ? raw[0] : raw
  if (typeof value === 'number') return value
  if (typeof value === 'boolean') return value ? 1 : 0
  return undefined
}

// the inline background position of a strip's frame for a state
export function stripPosition(
  role: SkinRole,
  state: unknown,
  scale: number,
  overrideValue?: number,
) {
  const strip = role.strip
  if (!strip || typeof state !== 'object' || state === null) return undefined
  const value = overrideValue ?? stripValueOf(role, state)
  if (typeof value !== 'number') return undefined
  const read = (key: string): unknown => Reflect.get(state, key)
  const stateMin = read('min')
  const stateMax = read('max')
  const min = strip.min ?? (typeof stateMin === 'number' ? stateMin : 0)
  const max = strip.max ?? (typeof stateMax === 'number' ? stateMax : 1)
  const [from, to, at] = strip.magnitude
    ? [0, Math.max(Math.abs(min), Math.abs(max)), Math.abs(value)]
    : [min, max, value]
  const fraction = to === from ? 0 : Math.min(1, Math.max(0, (at - from) / (to - from)))
  const columns = strip.columns
  if (columns && columns > 0) {
    const frame = Math.min(
      strip.count - 1,
      Math.max(0, Math.round(fraction * (strip.count - 1))),
    )
    const x = strip.at[0] + strip.step[0] * (frame % columns)
    const y = strip.at[1] + strip.step[1] * Math.floor(frame / columns)
    return `${px(-x * scale)} ${px(-y * scale)}`
  }
  const frame = Math.floor(fraction * (strip.count - 1))
  const x = strip.at[0] + strip.step[0] * frame
  const y = strip.at[1] + strip.step[1] * frame
  return `${px(-x * scale)} ${px(-y * scale)}`
}
