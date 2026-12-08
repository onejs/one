import { isStyleKey, styleField } from '../core/style/schema'
import { STYLE_SCHEMA } from '../core/style/style-schema'
import { flattenStyleObject } from '../globals/flatten-style'
import { semanticColorChannels } from '../native/semantic-color'
import { styleBindingField, type StyleBinding, type Value } from '../value/client'

export type RnStyleDeclarations = Record<string, string | number>

export type AnimatedRnStyleResult = {
  style: Record<string, unknown>
  bindings: readonly StyleBinding[]
  sources: readonly Value<unknown>[]
}

export type ResolvedRnStyle = {
  declarations: RnStyleDeclarations
  bindings?: readonly StyleBinding[]
  sources?: readonly Value<unknown>[]
}

type AnimatedRnStyleResolver = (input: unknown) => AnimatedRnStyleResult | undefined

let resolveAnimatedRnStyle: AnimatedRnStyleResolver | undefined

export function registerAnimatedRnStyleResolver(resolve: AnimatedRnStyleResolver): void {
  resolveAnimatedRnStyle = resolve
}

const PROPERTY_ALIASES: Record<string, string> = {
  experimental_backgroundImage: 'background-image',
  backgroundImage: 'background-image',
  experimental_backgroundSize: 'background-size',
  experimental_backgroundPosition: 'background-position',
  experimental_backgroundRepeat: 'background-repeat',
  _allowFontScaling: '-peach-allow-font-scaling',
  _maxFontSizeMultiplier: '-peach-max-font-size-multiplier',
  _dynamicTypeRamp: '-peach-dynamic-type-ramp',
}

const COLOR_KEYS = new Set([
  'color',
  'backgroundColor',
  'tintColor',
  'borderColor',
  'borderTopColor',
  'borderRightColor',
  'borderBottomColor',
  'borderLeftColor',
  'borderStartColor',
  'borderEndColor',
  'outlineColor',
  'shadowColor',
  'textShadowColor',
  'textDecorationColor',
  'textFillColor',
])

const TRANSFORM_PX_OPS = new Set([
  'translateX',
  'translateY',
  'translateZ',
  'perspective',
])

const kebabCache = new Map<string, string>()

function cssPropertyName(key: string): string {
  const alias = PROPERTY_ALIASES[key]
  if (alias !== undefined) return alias
  if (key.startsWith('--')) return key
  let cached = kebabCache.get(key)
  if (cached === undefined) {
    cached = key.replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase())
    kebabCache.set(key, cached)
  }
  return cached
}

function rgbaText(channels: readonly [number, number, number, number]): string {
  const r = Math.round(channels[0] * 255)
  const g = Math.round(channels[1] * 255)
  const b = Math.round(channels[2] * 255)
  const a = channels[3]
  return a === 1 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${a})`
}

function uint32ColorText(color: number): string {
  const r = (color >>> 24) & 255
  const g = (color >>> 16) & 255
  const b = (color >>> 8) & 255
  const a = (color & 255) / 255
  return a === 1 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${a})`
}

export function serializeColor(value: unknown, key: string): string {
  if (typeof value === 'string') return value
  if (typeof value === 'number' && value >>> 0 === value) return uint32ColorText(value)
  if (typeof value === 'object' && value !== null) {
    if ('dynamic' in value) {
      const dynamic: unknown = Reflect.get(value, 'dynamic')
      if (typeof dynamic !== 'object' || dynamic === null)
        throw new Error('native dynamic colors require light and dark values')
      if (
        Reflect.get(dynamic, 'highContrastLight') != null ||
        Reflect.get(dynamic, 'highContrastDark') != null
      )
        throw new Error('high-contrast dynamic colors require a core contrast value')
      const light = serializeColor(Reflect.get(dynamic, 'light'), key)
      const dark = serializeColor(Reflect.get(dynamic, 'dark'), key)
      return light === dark ? light : `light-dark(${light},${dark})`
    }
    if ('semantic' in value) {
      const light = semanticColorChannels(value, false)
      const dark = semanticColorChannels(value, true)
      if (light) {
        const l = rgbaText(light)
        const d = dark ? rgbaText(dark) : l
        return l === d ? l : `light-dark(${l},${d})`
      }
    }
  }
  throw new Error(`unsupported native color ${key}: ${JSON.stringify(value)}`)
}

function lengthText(value: unknown): string | undefined {
  if (typeof value === 'number') return Number.isFinite(value) ? `${value}px` : undefined
  if (typeof value === 'string') return value
  return undefined
}

function serializeBoxShadow(value: unknown): string | undefined {
  if (typeof value === 'string') return value
  const shadows = Array.isArray(value) ? value : [value]
  if (!shadows.length) return 'none'
  const parts: string[] = []
  for (const shadow of shadows) {
    if (!shadow || typeof shadow !== 'object') return undefined
    const inset = Boolean(Reflect.get(shadow, 'inset'))
    const x = lengthText(Reflect.get(shadow, 'offsetX') ?? 0)
    const y = lengthText(Reflect.get(shadow, 'offsetY') ?? 0)
    const blur = lengthText(Reflect.get(shadow, 'blurRadius') ?? 0)
    const spread = lengthText(Reflect.get(shadow, 'spreadDistance') ?? 0)
    if (!x || !y || !blur || !spread) return undefined
    const rawColor: unknown = Reflect.get(shadow, 'color')
    const color =
      rawColor === undefined ? undefined : serializeColor(rawColor, 'boxShadow')
    const tokens = [
      ...(inset ? ['inset'] : []),
      x,
      y,
      blur,
      spread,
      ...(color !== undefined ? [color] : []),
    ]
    parts.push(tokens.join(' '))
  }
  return parts.join(', ')
}

function serializeBackgroundImage(value: unknown): string {
  if (typeof value === 'string') return value
  if (!Array.isArray(value))
    throw new Error('native background images require a string or array')
  if (!value.length) return 'none'
  const layers: string[] = []
  for (const layer of value) {
    if (typeof layer === 'string') {
      layers.push(layer)
      continue
    }
    if (
      typeof layer !== 'object' ||
      layer === null ||
      !('type' in layer) ||
      layer.type !== 'linear-gradient' ||
      !('colorStops' in layer) ||
      !Array.isArray(layer.colorStops)
    )
      throw new Error(
        'native background images require CSS gradients or linear gradient records',
      )
    const args: string[] = []
    const direction: unknown = Reflect.get(layer, 'direction')
    if (direction != null) {
      if (typeof direction === 'string') {
        args.push(direction)
      } else if (typeof direction === 'object') {
        const type: unknown = Reflect.get(direction, 'type')
        const raw: unknown = Reflect.get(direction, 'value')
        if (type === 'angle' && typeof raw === 'number') args.push(`${raw}deg`)
        else if (raw != null) args.push(String(raw))
      }
    }
    for (const stop of layer.colorStops) {
      if (typeof stop !== 'object' || stop === null || !('color' in stop))
        throw new Error('native gradient requires color stop records')
      const color = serializeColor(stop.color, 'backgroundImage')
      const positions: unknown = Reflect.get(stop, 'positions')
      if (positions != null && !Array.isArray(positions))
        throw new Error('native gradient positions require an array')
      const stopParts = [color]
      if (Array.isArray(positions)) {
        for (const pos of positions) {
          if (pos == null) continue
          const formatted = lengthText(pos)
          if (!formatted) throw new Error('native gradient positions require lengths')
          stopParts.push(formatted)
        }
      }
      args.push(stopParts.join(' '))
    }
    layers.push(`linear-gradient(${args.join(', ')})`)
  }
  return layers.join(', ')
}

function serializeTransform(value: unknown): string {
  if (typeof value === 'string') return value
  if (!Array.isArray(value))
    throw new Error('native transform requires an array or string')
  if (!value.length) return 'none'
  const ops: string[] = []
  for (const operation of value) {
    if (!operation || typeof operation !== 'object')
      throw new Error('invalid native transform')
    for (const [name, input] of Object.entries(operation)) {
      if (name === 'matrix') {
        if (!Array.isArray(input) || !input.every((part) => typeof part === 'number'))
          throw new Error('invalid native transform matrix')
        ops.push(
          input.length === 16
            ? `matrix3d(${input.join(',')})`
            : `matrix(${input.join(',')})`,
        )
      } else if (typeof input === 'number') {
        ops.push(TRANSFORM_PX_OPS.has(name) ? `${name}(${input}px)` : `${name}(${input})`)
      } else if (typeof input === 'string') {
        ops.push(`${name}(${input})`)
      } else {
        throw new Error('invalid native transform ' + name)
      }
    }
  }
  return ops.length ? ops.join(' ') : 'none'
}

function serializeTransformOrigin(value: unknown): string {
  if (typeof value === 'string') return value
  if (
    Array.isArray(value) &&
    value.every((part) => typeof part === 'string' || typeof part === 'number')
  )
    return value.map((part) => (typeof part === 'number' ? `${part}px` : part)).join(' ')
  throw new Error('native transform origin requires an array or string')
}

function serializeFlat(
  flat: object,
  omitFields?: ReadonlySet<number>,
): RnStyleDeclarations {
  const declarations: RnStyleDeclarations = {}
  for (const key in flat) {
    const value: unknown = Reflect.get(flat, key)
    if (value == null) continue
    if (key.startsWith('--')) {
      if (typeof value === 'string') declarations[key] = value
      else if (typeof value === 'number' && Number.isFinite(value))
        declarations[key] = value
      continue
    }
    const known = isStyleKey(key)
    if (known && omitFields?.has(styleField(key))) continue
    if (key === 'experimental_backgroundImage' || key === 'backgroundImage') {
      declarations['background-image'] = serializeBackgroundImage(value)
      continue
    }
    if (key === 'boxShadow') {
      const formatted = serializeBoxShadow(value)
      if (formatted !== undefined) declarations['box-shadow'] = formatted
      continue
    }
    if (key === 'transform') {
      declarations.transform = serializeTransform(value)
      continue
    }
    if (key === 'transformOrigin') {
      declarations['transform-origin'] = serializeTransformOrigin(value)
      continue
    }
    if (key === 'shadowOffset' || key === 'textShadowOffset') {
      if (typeof value !== 'object')
        throw new Error('native shadowOffset requires width and height')
      const width: unknown = Reflect.get(value, 'width') ?? 0
      const height: unknown = Reflect.get(value, 'height') ?? 0
      if (typeof width !== 'number' || typeof height !== 'number')
        throw new Error('native shadowOffset requires numeric width and height')
      declarations[cssPropertyName(key)] = `${width} ${height}`
      continue
    }
    if (key === 'fontVariant') {
      if (Array.isArray(value)) declarations['font-variant'] = value.join(' ')
      else if (typeof value === 'string') declarations['font-variant'] = value
      continue
    }
    if (COLOR_KEYS.has(key)) {
      declarations[cssPropertyName(key)] = serializeColor(value, key)
      continue
    }
    if (typeof value === 'boolean') {
      if (known && STYLE_SCHEMA[key].kind === 'boolean')
        declarations[cssPropertyName(key)] = value ? 1 : 0
      continue
    }
    if (typeof value === 'number') {
      if (Number.isFinite(value)) declarations[cssPropertyName(key)] = value
      continue
    }
    if (typeof value === 'string') {
      declarations[cssPropertyName(key)] = value
      continue
    }
  }
  return declarations
}

const staticCache = new WeakMap<object, RnStyleDeclarations>()
const EMPTY_DECLARATIONS: RnStyleDeclarations = {}

export function rnInlineStyle(
  input: unknown,
  omitFields?: ReadonlySet<number>,
): RnStyleDeclarations {
  if (typeof input !== 'object' || input === null) return EMPTY_DECLARATIONS
  const cached = omitFields ? undefined : staticCache.get(input)
  if (cached) return cached
  const flat = flattenStyleObject(input)
  if (!flat) return EMPTY_DECLARATIONS
  const declarations = serializeFlat(flat, omitFields)
  if (!omitFields) staticCache.set(input, declarations)
  return declarations
}

export function rnHiddenDisplay(input: unknown): string | undefined {
  const flat = flattenStyleObject(input)
  if (!flat) return undefined
  const value: unknown = Reflect.get(flat, 'display')
  return typeof value === 'string' ? value : undefined
}

export function resolveRnStyle(
  input: unknown,
  extraBindings?: readonly StyleBinding[],
  overrides?: { hiddenDisplay?: string; detachPointerEvents?: boolean },
): ResolvedRnStyle {
  const animated =
    typeof input === 'object' && input !== null
      ? resolveAnimatedRnStyle?.(input)
      : undefined
  const bindings =
    animated?.bindings.length && extraBindings?.length
      ? [...animated.bindings, ...extraBindings]
      : animated?.bindings.length
        ? animated.bindings
        : extraBindings?.length
          ? extraBindings
          : undefined
  let omitFields: Set<number> | undefined
  if (bindings) {
    omitFields = new Set<number>()
    for (const binding of bindings) omitFields.add(styleBindingField(binding))
  }
  let declarations: RnStyleDeclarations
  if (animated) {
    declarations = serializeFlat(animated.style, omitFields)
  } else {
    declarations = rnInlineStyle(input, omitFields)
  }
  if (overrides?.hiddenDisplay !== undefined || overrides?.detachPointerEvents) {
    declarations = {
      ...declarations,
      ...(overrides.hiddenDisplay !== undefined
        ? { display: overrides.hiddenDisplay }
        : undefined),
      ...(overrides.detachPointerEvents ? { 'pointer-events': 'none' } : undefined),
    }
  }
  return {
    declarations,
    bindings,
    sources: animated?.sources.length ? animated.sources : undefined,
  }
}
