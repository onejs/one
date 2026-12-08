declare function require(id: string): typeof import('./dom-inline-style-parse')

type InlineDeclaration = { value: string; important: boolean }
export type InlineStyle = ReadonlyMap<string, InlineDeclaration>

const UNITLESS = new Set(
  'animationIterationCount aspectRatio borderImageOutset borderImageSlice borderImageWidth boxFlex boxFlexGroup boxOrdinalGroup columnCount columns flex flexGrow flexPositive flexShrink flexNegative flexOrder gridArea gridRow gridRowEnd gridRowSpan gridRowStart gridColumn gridColumnEnd gridColumnSpan gridColumnStart fontWeight lineClamp lineHeight opacity order orphans scale tabSize widows zIndex zoom fillOpacity floodOpacity stopOpacity strokeDasharray strokeDashoffset strokeMiterlimit strokeOpacity strokeWidth'.split(
    ' ',
  ),
)

export function cssPropertyName(name: string) {
  if (name === 'cssFloat') return 'float'
  return name.startsWith('--')
    ? name
    : name
        .replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase())
        .replace(/^ms-/, '-ms-')
}

export function reactStyleProperty(name: string, value: unknown) {
  if (value === null || value === undefined || typeof value === 'boolean' || value === '')
    return
  const cssValue =
    typeof value === 'number' &&
    value !== 0 &&
    !UNITLESS.has(name) &&
    !name.startsWith('--')
      ? value + 'px'
      : String(value).trim()
  return [cssPropertyName(name), cssValue] as const
}

export function reactInlineStyle(style?: object) {
  const declarations = new Map<string, InlineDeclaration>()
  for (const [name, value] of Object.entries(style ?? {})) {
    const entry = reactStyleProperty(name, value)
    if (entry) declarations.set(entry[0], { value: entry[1], important: false })
  }
  return declarations
}

export function inlineStyleText(declarations: InlineStyle) {
  return Array.from(
    declarations,
    ([name, { value, important }]) =>
      name + ': ' + value + (important ? ' !important' : '') + ';',
  ).join(' ')
}

const normProp = (name: string) => {
  const s = String(name)
  return s.startsWith('--') ? s : s.toLowerCase()
}

export class DOMInlineStyle {
  constructor(
    private readonly read: () => InlineStyle,
    private readonly write: (style: InlineStyle) => void,
    private readonly supports: (property: string, value: string) => boolean,
  ) {
    return new Proxy(this, {
      get(target, key, receiver) {
        if (typeof key !== 'string' || key in target)
          return Reflect.get(target, key, receiver)
        if (/^(0|[1-9]\d*)$/.test(key)) return target.item(Number(key)) || undefined
        return target.getPropertyValue(cssPropertyName(key))
      },
      set(target, key, value, receiver) {
        if (typeof key !== 'string' || key in target)
          return Reflect.set(target, key, value, receiver)
        target.setProperty(cssPropertyName(key), value)
        return true
      },
    })
  }

  get length() {
    return this.read().size
  }

  get cssText() {
    return inlineStyleText(this.read())
  }

  set cssText(value: string) {
    this.write(
      require('./dom-inline-style-parse').parseInlineCssText(
        String(value),
        this.supports,
      ),
    )
  }

  item(index: number) {
    return Array.from(this.read().keys())[index >>> 0] ?? ''
  }

  getPropertyValue(name: string) {
    return this.read().get(normProp(name))?.value ?? ''
  }

  getPropertyPriority(name: string) {
    return this.read().get(normProp(name))?.important ? 'important' : ''
  }

  setProperty(name: string, value: string | null, priority?: string | null) {
    const property = normProp(name)
    const text = value == null ? '' : String(value)
    if (!text) {
      this.removeProperty(property)
      return
    }
    const flag = priority == null ? '' : String(priority).toLowerCase()
    if (flag && flag !== 'important') return
    const normalized = text.trim()
    const current = this.read()
    const existing = current.get(property)
    if (existing?.value === normalized && existing.important === !!flag) return
    if (!this.supports(property, normalized)) return
    const next = new Map(current)
    next.set(property, { value: normalized, important: !!flag })
    this.write(next)
  }

  removeProperty(name: string) {
    const property = normProp(name)
    const current = this.read()
    const value = current.get(property)
    if (!value) return ''
    const next = new Map(current)
    next.delete(property)
    this.write(next)
    return value.value
  }
}
