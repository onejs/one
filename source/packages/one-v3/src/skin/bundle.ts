import { defineSkin } from './compile'
import { readZip } from './zip'
import type {
  Anchor,
  BitmapFont,
  CSSValue,
  Edges,
  Frame,
  Layer,
  MotionProfile,
  Point,
  ShaderLayer,
  Skin,
  SkinCue,
  SkinDefinition,
  SkinPart,
  SkinSheet,
  SkinSound,
  SkinStateBinding,
  SkinStyle,
  Sprite,
  StateValue,
  Strip,
} from './types'

// a `.oneskin` is a zip holding `skin.json`, a skin definition as plain data,
// beside the PNG sheets, sounds and WGSL it names. it carries no code: the
// manifest is read field by field, a sheet's or sound's `src` and a shader's
// `source` name entries of the archive, and css values are plain tokens that
// cannot open a rule, load a url or reach outside the skin's own parts. an app
// that sizes its surface in sheet pixels passes the scale it draws at.

const MAX_ENTRY_BYTES = 8 << 20
const MAX_BUNDLE_BYTES = 128 << 20
const MANIFEST = 'skin.json'
const sounds: Record<string, string> = {
  wav: 'audio/wav',
  mp3: 'audio/mpeg',
  ogg: 'audio/ogg',
  m4a: 'audio/mp4',
}

export async function loadSkinBundle(
  archive: ArrayBuffer,
  scale?: number,
): Promise<Skin> {
  const files = await readZip(archive, () => true, MAX_ENTRY_BYTES, MAX_BUNDLE_BYTES)
  const manifest = files.get(MANIFEST)
  if (!manifest) throw new Error(`a .oneskin needs ${MANIFEST}`)
  const file = (path: string, at: string) => {
    const bytes = files.get(path)
    if (!bytes) throw new Error(`${at}: the archive has no "${path}"`)
    return bytes
  }
  const assets: Assets = {
    sheet(path, at) {
      const bytes = file(path, at)
      if (!path.toLowerCase().endsWith('.png')) throw new Error(`${at}: sheets are PNG`)
      const [width, height] = pngSize(bytes, at)
      return { src: dataURL('image/png', bytes), width, height }
    },
    sound(path, at) {
      const extension = path.split('.').pop()?.toLowerCase() ?? ''
      if (!Object.hasOwn(sounds, extension))
        throw new Error(`${at}: sounds are ${Object.keys(sounds).join(', ')}`)
      return dataURL(sounds[extension], file(path, at))
    },
    shader(path, at) {
      if (!path.toLowerCase().endsWith('.wgsl'))
        throw new Error(`${at}: shaders are WGSL`)
      return new TextDecoder().decode(file(path, at))
    },
  }
  const json: unknown = JSON.parse(new TextDecoder().decode(manifest))
  const definition = readDefinition(json, assets)
  return defineSkin(scale === undefined ? definition : { ...definition, scale })
}

type Assets = {
  sheet(path: string, at: string): SkinSheet
  sound(path: string, at: string): string
  shader(path: string, at: string): string
}

function dataURL(type: string, bytes: Uint8Array) {
  let binary = ''
  for (let index = 0; index < bytes.length; index += 0x8000)
    binary += String.fromCharCode(...bytes.subarray(index, index + 0x8000))
  return `data:${type};base64,${btoa(binary)}`
}

function pngSize(bytes: Uint8Array, at: string): Point {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  if (
    bytes.length < 33 ||
    view.getUint32(0) !== 0x89504e47 ||
    view.getUint32(4) !== 0x0d0a1a0a ||
    view.getUint32(8) !== 13 ||
    view.getUint32(12) !== 0x49484452
  )
    throw new Error(`${at}: not a PNG`)
  const width = view.getUint32(16)
  const height = view.getUint32(20)
  if (!width || !height || width > 0x7fffffff || height > 0x7fffffff)
    throw new Error(`${at}: invalid PNG dimensions`)
  return [width, height]
}

// readers: each takes untrusted json and the path it sits at, and returns the
// typed value or throws naming that path

function object(
  value: unknown,
  at: string,
  keys: readonly string[],
): Record<string, unknown> {
  if (typeof value !== 'object' || value === null || Array.isArray(value))
    throw new Error(`${at}: expected an object`)
  for (const key of Object.keys(value))
    if (!keys.includes(key)) throw new Error(`${at}: unknown field "${key}"`)
  return Object.fromEntries(Object.entries(value))
}

function dictionary<T>(
  value: unknown,
  at: string,
  read: (entry: unknown, at: string) => T,
): Record<string, T> {
  if (typeof value !== 'object' || value === null || Array.isArray(value))
    throw new Error(`${at}: expected an object`)
  return Object.fromEntries(
    Object.entries(value).map(([key, entry]) => {
      name(key, `${at}.${key}`)
      return [key, read(entry, `${at}.${key}`)]
    }),
  )
}

function list<T>(
  value: unknown,
  at: string,
  read: (entry: unknown, at: string) => T,
): T[] {
  if (!Array.isArray(value)) throw new Error(`${at}: expected a list`)
  return value.map((entry, index) => read(entry, `${at}[${index}]`))
}

function optional<T>(
  value: unknown,
  at: string,
  read: (value: unknown, at: string) => T,
): T | undefined {
  return value === undefined ? undefined : read(value, at)
}

function string(value: unknown, at: string): string {
  if (typeof value !== 'string') throw new Error(`${at}: expected a string`)
  return value
}

function number(value: unknown, at: string): number {
  if (typeof value !== 'number' || !Number.isFinite(value))
    throw new Error(`${at}: expected a finite number`)
  return value
}

function boolean(value: unknown, at: string): boolean {
  if (typeof value !== 'boolean') throw new Error(`${at}: expected true or false`)
  return value
}

function oneOf<T extends string>(options: readonly T[]) {
  return (value: unknown, at: string): T => {
    const found = options.find((option) => option === value)
    if (found === undefined)
      throw new Error(`${at}: expected one of ${options.join(', ')}`)
    return found
  }
}

function name(value: unknown, at: string): string {
  const text = string(value, at)
  if (!/^[a-zA-Z0-9_.-]{1,64}$/.test(text))
    throw new Error(`${at}: names are letters, digits, _, . and -`)
  return text
}

function identifier(value: unknown, at: string): string {
  const text = string(value, at)
  if (!/^[a-zA-Z_][a-zA-Z0-9_]{0,63}$/.test(text))
    throw new Error(`${at}: not an identifier`)
  return text
}

function point(value: unknown, at: string): Point {
  const [x, y, ...rest] = list(value, at, number)
  if (x === undefined || y === undefined || rest.length)
    throw new Error(`${at}: expected [x, y]`)
  return [x, y]
}

function edges(value: unknown, at: string): Edges {
  const [top, right, bottom, left, ...rest] = list(value, at, number)
  if (
    left === undefined ||
    top === undefined ||
    right === undefined ||
    bottom === undefined ||
    rest.length
  )
    throw new Error(`${at}: expected [top, right, bottom, left]`)
  return [top, right, bottom, left]
}

const pseudo = new Set(['hover', 'active', 'focus', 'focus-visible', 'focus-within'])

function state(value: string, at: string): string {
  if (value === 'default') return value
  for (const part of value.split(':'))
    if (!pseudo.has(part) && !/^[a-z][a-z0-9-]*(=[a-zA-Z0-9_.-]+)?$/.test(part))
      throw new Error(`${at}: invalid state "${value}"`)
  return value
}

function stateValue<T>(read: (value: unknown, at: string) => T) {
  return (value: unknown, at: string): StateValue<T> => {
    if (typeof value !== 'object' || value === null || Array.isArray(value))
      return read(value, at)
    return Object.fromEntries(
      Object.entries(value).map(([key, entry]) => [
        state(key, `${at}.${key}`),
        read(entry, `${at}.${key}`),
      ]),
    )
  }
}

// css text with no rule, block, escape, comment or resource fetch
function cssText(value: unknown, at: string): string {
  const text = string(value, at)
  if (
    /[{};<>\\@!]|\/\*/.test(text) ||
    /\b(url|image|image-set|src|element)\s*\(/i.test(text)
  )
    throw new Error(`${at}: css values cannot open rules, escape or load resources`)
  return text
}

function cssValue(value: unknown, at: string): CSSValue {
  return typeof value === 'number' ? number(value, at) : cssText(value, at)
}

function style(value: unknown, at: string): SkinStyle {
  if (typeof value !== 'object' || value === null || Array.isArray(value))
    throw new Error(`${at}: expected an object`)
  return Object.fromEntries(
    Object.entries(value).map(([property, entry]) => {
      if (!/^(--)?[a-zA-Z][a-zA-Z0-9-]{0,63}$/.test(property))
        throw new Error(`${at}.${property}: invalid css property`)
      return [property, stateValue(cssValue)(entry, `${at}.${property}`)]
    }),
  )
}

function sprite(value: unknown, at: string): Sprite {
  const field = object(value, at, ['sheet', 'size', 'at'])
  return {
    sheet: stateValue(name)(field.sheet, `${at}.sheet`),
    size: point(field.size, `${at}.size`),
    at: stateValue(point)(field.at, `${at}.at`),
  }
}

function strip(value: unknown, at: string): Strip {
  const field = object(value, at, [
    'sheet',
    'at',
    'size',
    'step',
    'count',
    'columns',
    'value',
    'min',
    'max',
    'magnitude',
  ])
  return {
    sheet: stateValue(name)(field.sheet, `${at}.sheet`),
    at: point(field.at, `${at}.at`),
    size: point(field.size, `${at}.size`),
    step: point(field.step, `${at}.step`),
    count: number(field.count, `${at}.count`),
    columns: optional(field.columns, `${at}.columns`, number),
    value: name(field.value, `${at}.value`),
    min: optional(field.min, `${at}.min`, number),
    max: optional(field.max, `${at}.max`, number),
    magnitude: optional(field.magnitude, `${at}.magnitude`, boolean),
  }
}

function frame(value: unknown, at: string): Frame {
  const field = object(value, at, ['sheet', 'slice', 'width', 'repeat', 'fill'])
  return {
    sheet: stateValue(name)(field.sheet, `${at}.sheet`),
    slice: edges(field.slice, `${at}.slice`),
    width: optional(field.width, `${at}.width`, edges),
    repeat: optional(
      field.repeat,
      `${at}.repeat`,
      oneOf(['stretch', 'round', 'space', 'repeat']),
    ),
    fill: optional(field.fill, `${at}.fill`, boolean),
  }
}

function binding(value: unknown, at: string): SkinStateBinding {
  const field = object(value, at, ['state', 'equals'])
  const { equals } = field
  if (
    equals !== undefined &&
    typeof equals !== 'string' &&
    typeof equals !== 'number' &&
    typeof equals !== 'boolean'
  )
    throw new Error(`${at}.equals: expected a string, number or boolean`)
  return { state: name(field.state, `${at}.state`), equals }
}

const anchors: readonly Anchor[] = [
  'fill',
  'top-left',
  'top',
  'top-right',
  'right',
  'bottom-right',
  'bottom',
  'bottom-left',
  'left',
  'center',
]

function layer(assets: Assets) {
  return (value: unknown, at: string): Layer => {
    const field = object(value, at, [
      'slot',
      'anchor',
      'offset',
      'size',
      'style',
      'sprite',
      'frame',
      'shader',
    ])
    return {
      slot: oneOf(['underlay', 'overlay'] as const)(field.slot, `${at}.slot`),
      anchor: optional(field.anchor, `${at}.anchor`, oneOf(anchors)),
      offset: optional(field.offset, `${at}.offset`, point),
      size: optional(field.size, `${at}.size`, point),
      style: optional(field.style, `${at}.style`, style),
      sprite: optional(field.sprite, `${at}.sprite`, sprite),
      frame: optional(field.frame, `${at}.frame`, frame),
      shader: optional(field.shader, `${at}.shader`, (shader, path): ShaderLayer => {
        const entry = object(shader, path, ['source', 'animated', 'effect', 'uniforms'])
        return {
          source: assets.shader(string(entry.source, `${path}.source`), `${path}.source`),
          animated: optional(entry.animated, `${path}.animated`, boolean),
          effect: optional(entry.effect, `${path}.effect`, boolean),
          uniforms: optional(entry.uniforms, `${path}.uniforms`, (uniforms, place) =>
            Object.fromEntries(
              Object.entries(
                dictionary(uniforms, place, (uniform, spot) =>
                  typeof uniform === 'number'
                    ? number(uniform, spot)
                    : binding(uniform, spot),
                ),
              ).map(([key, uniform]) => [identifier(key, `${place}.${key}`), uniform]),
            ),
          ),
        }
      }),
    }
  }
}

function part(assets: Assets) {
  return (value: unknown, at: string): SkinPart => {
    const field = object(value, at, [
      'style',
      'sprite',
      'strip',
      'frame',
      'layers',
      'motion',
      'cues',
      'shape',
    ])
    return {
      style: optional(field.style, `${at}.style`, style),
      sprite: optional(field.sprite, `${at}.sprite`, sprite),
      strip: optional(field.strip, `${at}.strip`, strip),
      frame: optional(field.frame, `${at}.frame`, frame),
      layers: optional(field.layers, `${at}.layers`, (layers, path) =>
        list(layers, path, layer(assets)),
      ),
      motion: optional(field.motion, `${at}.motion`, name),
      cues: optional(field.cues, `${at}.cues`, (cues, path) =>
        list(cues, path, (cue, place): SkinCue => {
          const entry = object(cue, place, ['on', 'sound', 'haptic'])
          const on = binding(entry.on, `${place}.on`)
          const sound = optional(entry.sound, `${place}.sound`, name)
          const haptic = optional(
            entry.haptic,
            `${place}.haptic`,
            oneOf(['selection', 'light', 'medium', 'heavy', 'soft', 'rigid'] as const),
          )
          if (sound !== undefined) return { on, sound, haptic }
          if (haptic !== undefined) return { on, haptic }
          throw new Error(`${place}: a cue needs a sound or a haptic`)
        }),
      ),
      shape: optional(field.shape, `${at}.shape`, cssText),
    }
  }
}

function font(value: unknown, at: string): BitmapFont {
  const field = object(value, at, [
    'sheet',
    'size',
    'rows',
    'origin',
    'caseless',
    'fallback',
  ])
  return {
    sheet: name(field.sheet, `${at}.sheet`),
    size: point(field.size, `${at}.size`),
    rows: list(field.rows, `${at}.rows`, string),
    origin: optional(field.origin, `${at}.origin`, point),
    caseless: optional(field.caseless, `${at}.caseless`, boolean),
    fallback: optional(field.fallback, `${at}.fallback`, string),
  }
}

function motion(value: unknown, at: string): MotionProfile {
  const field = object(value, at, [
    'kind',
    'stiffness',
    'damping',
    'mass',
    'velocity',
    'restMs',
  ])
  if (oneOf(['spring', 'snap'] as const)(field.kind, `${at}.kind`) === 'snap')
    return { kind: 'snap' }
  return {
    kind: 'spring',
    stiffness: number(field.stiffness, `${at}.stiffness`),
    damping: number(field.damping, `${at}.damping`),
    mass: number(field.mass, `${at}.mass`),
    velocity: optional(field.velocity, `${at}.velocity`, number),
    restMs: optional(field.restMs, `${at}.restMs`, number),
  }
}

function readDefinition(value: unknown, assets: Assets): SkinDefinition {
  const field = object(value, MANIFEST, [
    'name',
    'scale',
    'sheets',
    'fonts',
    'motion',
    'sounds',
    'parts',
  ])
  return {
    name: name(field.name, 'name'),
    scale: optional(field.scale, 'scale', number),
    sheets: optional(field.sheets, 'sheets', (sheets, at) =>
      dictionary(sheets, at, (sheet, path) => {
        const entry = object(sheet, path, ['src', 'rendering'])
        return {
          ...assets.sheet(string(entry.src, `${path}.src`), `${path}.src`),
          rendering: optional(
            entry.rendering,
            `${path}.rendering`,
            oneOf(['pixelated', 'auto'] as const),
          ),
        }
      }),
    ),
    fonts: optional(field.fonts, 'fonts', (fonts, at) => dictionary(fonts, at, font)),
    motion: optional(field.motion, 'motion', (profiles, at) =>
      dictionary(profiles, at, motion),
    ),
    sounds: optional(field.sounds, 'sounds', (entries, at) =>
      dictionary(entries, at, (sound, path): SkinSound => {
        const entry = object(sound, path, ['src', 'volume'])
        return {
          src: assets.sound(string(entry.src, `${path}.src`), `${path}.src`),
          volume: optional(entry.volume, `${path}.volume`, number),
        }
      }),
    ),
    parts: dictionary(field.parts, 'parts', part(assets)),
  }
}
