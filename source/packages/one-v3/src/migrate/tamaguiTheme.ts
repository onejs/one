// exports tamagui theme variables and named scopes. the variables keep
// tamagui's names, so `$background` becomes
// `var(--background)` and `$4` space becomes `var(--c-space-4)`.

type Value = string | number

type TamaguiVariable = { name: string; val: Value }
type TamaguiThemeInput = {
  tokens: Record<string, Record<string, TamaguiVariable>>
  themes: Record<string, Record<string, TamaguiVariable | Value>>
  fontsParsed: Record<
    string,
    Record<string, TamaguiVariable | Record<string, TamaguiVariable>>
  >
  defaultFont?: string
}

type ExportedTheme = { css: string; palettes: string }

type Theme = TamaguiThemeInput['themes'][string]

function isVariable(value: unknown): value is TamaguiVariable {
  return (
    typeof value === 'object' &&
    value !== null &&
    'name' in value &&
    typeof value.name === 'string' &&
    'val' in value &&
    (typeof value.val === 'string' || typeof value.val === 'number')
  )
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

// the boundary: a module's export is checked once and typed from here in
export function readTamaguiConfig(config: unknown): TamaguiThemeInput {
  if (!isRecord(config) || !isRecord(config.tokens) || !isRecord(config.themes)) {
    throw new Error('expected a config made by createTamagui, with tokens and themes')
  }
  const tokens: TamaguiThemeInput['tokens'] = {}
  for (const [group, entries] of Object.entries(config.tokens)) {
    if (!isRecord(entries)) continue
    tokens[group] = {}
    for (const [key, entry] of Object.entries(entries)) {
      if (isVariable(entry)) tokens[group][key] = entry
    }
  }
  const themes: TamaguiThemeInput['themes'] = {}
  for (const [name, theme] of Object.entries(config.themes)) {
    if (!isRecord(theme)) continue
    themes[name] = {}
    for (const [key, entry] of Object.entries(theme)) {
      if (isVariable(entry) || typeof entry === 'string' || typeof entry === 'number') {
        themes[name][key] = entry
      }
    }
  }
  const fontsParsed: TamaguiThemeInput['fontsParsed'] = {}
  if (isRecord(config.fontsParsed)) {
    for (const [font, parsed] of Object.entries(config.fontsParsed)) {
      if (!isRecord(parsed)) continue
      fontsParsed[font] = {}
      for (const [part, entry] of Object.entries(parsed)) {
        if (isVariable(entry)) fontsParsed[font][part] = entry
        else if (isRecord(entry)) {
          const scale: Record<string, TamaguiVariable> = {}
          for (const [key, step] of Object.entries(entry))
            if (isVariable(step)) scale[key] = step
          fontsParsed[font][part] = scale
        }
      }
    }
  }
  const defaultFont =
    typeof config.defaultFont === 'string' ? config.defaultFont : undefined
  return { tokens, themes, fontsParsed, defaultFont }
}

// tamagui writes numbers as pixels except a z-index and a font weight
function cssValue(value: Value, unitless: boolean) {
  return typeof value === 'number' && !unitless ? `${value}px` : String(value)
}

function themeValue(entry: TamaguiVariable | Value) {
  return String(isVariable(entry) ? entry.val : entry)
}

function scheme(light: string, dark: string) {
  return light === dark ? light : `light-dark(${light}, ${dark})`
}

function fontDeclarations(font: TamaguiThemeInput['fontsParsed'][string]) {
  const declarations = new Map<string, string>()
  for (const [part, entry] of Object.entries(font)) {
    const steps = isVariable(entry) ? [entry] : Object.values(entry)
    for (const step of steps) {
      declarations.set(`--${step.name}`, cssValue(step.val, part === 'weight'))
    }
  }
  return declarations
}

function block(selector: string, declarations: Map<string, string>) {
  const lines = [...declarations].map(([name, value]) => `  ${name}: ${value};`)
  return `${selector} {\n${lines.join('\n')}\n}\n`
}

function themeSelector(name: string) {
  const value = name.replace(/["\\\x00-\x1f\x7f]/g, (char) =>
    char === '\0' ? '\uFFFD' : `\\${char.charCodeAt(0).toString(16)} `,
  )
  return `:where([data-theme="${value}"])`
}

function objectSource(declarations: Map<string, string>) {
  const lines = [...declarations].map(
    ([name, value]) => `  ${JSON.stringify(name)}: ${JSON.stringify(value)},`,
  )
  return `{\n${lines.join('\n')}\n}`
}

export function exportTamaguiTheme(
  input: TamaguiThemeInput,
  source: string,
  scopeNames?: readonly string[],
): ExportedTheme {
  const { light, dark } = input.themes
  if (!light || !dark) throw new Error('expected light and dark themes')
  const root = new Map<string, string>([['color-scheme', 'light dark']])

  // aliases such as width share their variables with size, so a name is written once
  for (const [group, entries] of Object.entries(input.tokens)) {
    for (const entry of Object.values(entries)) {
      const name = `--${entry.name}`
      if (!root.has(name)) root.set(name, cssValue(entry.val, group === 'zIndex'))
    }
  }

  const fontNames = Object.keys(input.fontsParsed)
  const defaultFont =
    input.defaultFont ?? (fontNames.includes('body') ? 'body' : fontNames[0])
  const defaultFontDeclarations = defaultFont
    ? fontDeclarations(input.fontsParsed[defaultFont])
    : new Map<string, string>()
  for (const [name, value] of defaultFontDeclarations) root.set(name, value)
  // tamagui gives every font the same variable names and scopes them by class;
  // here another font's family gets a name of its own beside the default's
  for (const font of fontNames) {
    const family = font === defaultFont ? undefined : input.fontsParsed[font].family
    if (family && isVariable(family))
      root.set(`--${family.name}-${font}`, cssValue(family.val, false))
  }

  const both = (key: string) =>
    scheme(themeValue(light[key]), themeValue(dark[key] ?? light[key]))
  for (const key of Object.keys(light)) root.set(`--${key}`, both(key))

  // a sub-theme sets every key any sub-theme changes, so palettes nest like tamagui's themes
  const subThemes = new Map<string, { light?: Theme; dark?: Theme }>()
  for (const [name, theme] of Object.entries(input.themes)) {
    const match = /^(light|dark)_(.+)$/.exec(name)
    if (!match) continue
    const [, mode, sub] = match
    const pair = subThemes.get(sub) ?? {}
    pair[mode === 'light' ? 'light' : 'dark'] = theme
    subThemes.set(sub, pair)
  }
  const scopes = new Set(scopeNames ?? subThemes.keys())
  for (const name of scopes) {
    if (!subThemes.has(name)) throw new Error(`unknown theme scope "${name}"`)
  }
  const varying = new Set<string>()
  const noteChanges = (theme: Theme | undefined, base: Theme) => {
    for (const [key, entry] of Object.entries(theme ?? {})) {
      if (themeValue(entry) !== themeValue(base[key] ?? entry)) varying.add(key)
    }
  }
  for (const pair of subThemes.values()) {
    noteChanges(pair.light, light)
    noteChanges(pair.dark, dark)
  }
  const keys = Object.keys(light).filter((key) => varying.has(key))
  for (const key of varying) if (!keys.includes(key)) keys.push(key)

  const header = `generated from ${source} by one's tamagui theme export; edits will be replaced`
  const styles = [block(':root', root)]
  const exports: string[] = []
  for (const [sub, pair] of [...subThemes].sort(([a], [b]) => a.localeCompare(b))) {
    const lightTheme = pair.light ?? light
    const darkTheme = pair.dark ?? dark
    const declarations = new Map<string, string>()
    for (const key of keys) {
      const lightValue = themeValue(lightTheme[key] ?? light[key])
      const darkValue = themeValue(darkTheme[key] ?? dark[key] ?? lightTheme[key])
      declarations.set(`--${key}`, scheme(lightValue, darkValue))
    }
    if (scopes.has(sub)) styles.push(block(themeSelector(sub), declarations))
    exports.push(`export const ${identifier(sub)} = ${objectSource(declarations)}\n`)
  }
  for (const font of fontNames) {
    if (font === defaultFont) continue
    exports.push(
      `export const font_${identifier(font)} = ${objectSource(fontDeclarations(input.fontsParsed[font]))}\n`,
    )
  }

  return {
    css: `/* ${header} */\n${styles.join('\n')}`,
    palettes: `// ${header}\n${exports.join('\n')}`,
  }
}

function identifier(name: string) {
  const safe = name.replace(/[^A-Za-z0-9_$]/g, '_')
  return /^[0-9]/.test(safe) ? `_${safe}` : safe
}
