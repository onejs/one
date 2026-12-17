import manifest from '../capabilities/manifest.generated.json'
import type { Report, SourceParsers } from './types'

const css = new Map<string, readonly string[]>(Object.entries(manifest.css))
const pseudoClasses = new Set(manifest.pseudoClasses)
const pseudoElements = new Set(manifest.pseudoElements)
// the build inlines @import, @charset only names the file's encoding, and Tailwind v4's
// PostCSS plugin compiles its directives away (docs/guides-css.md)
const atRules = new Set([
  ...manifest.atRules,
  'import',
  'charset',
  'theme',
  'source',
  'utility',
  'variant',
  'custom-variant',
  'apply',
  'reference',
  'config',
  'plugin',
])
const nativeOnlyProperties = new Set(manifest.nativeOnlyProperties)
const cssWide = /^(?:inherit|initial|unset|revert|revert-layer)$/i
const substitutions = /\b(?:var|env|if|attr|anchor|anchor-size)\(/i
const cssValueMargins =
  /^(?:[ \t\n\f\r]|\/\*(?:[^*]|\*(?!\/))*\*\/)+|(?:[ \t\n\f\r]|\/\*(?:[^*]|\*(?!\/))*\*\/)+$/g

export function checkDeclaration(
  name: string,
  value: string | number | undefined,
  at: number,
  report: Report,
  shared: boolean,
  scanStylesheet: SourceParsers['scanStylesheet'],
  grammar?: number,
) {
  if (name.startsWith('--')) return
  const property =
    (name.startsWith('ms') && /[A-Z]/.test(name[2] ?? '') ? '-' : '') +
    (name.includes('-')
      ? name.toLowerCase()
      : name.replace(/[A-Z]/g, (letter) => '-' + letter.toLowerCase()))
  const keywords = css.get(property)
  if (!keywords) {
    report(
      'css-property',
      at,
      `"${name}" is unavailable in One's native CSS engine.`,
      'Use a supported CSS property or move this style to a web-only file.',
    )
    return
  }
  if (shared && nativeOnlyProperties.has(property)) {
    report(
      'css-property',
      at,
      `"${name}" is a React Native name that browsers drop.`,
      'Write the CSS property, such as paddingInline for paddingHorizontal.',
    )
    return
  }
  if (
    typeof value !== 'string' ||
    !value ||
    cssWide.test(value) ||
    substitutions.test(value) ||
    /(?:^|\s)-apple-system-[\w-]+/.test(value)
  )
    return
  if (
    keywords.length &&
    /^[a-z-]+$/i.test(value) &&
    !keywords.includes(value.toLowerCase())
  ) {
    report(
      'css-value',
      at,
      `"${value}" is valid CSS but One's native engine drops it for "${name}".`,
      `Use one of: ${keywords.join(', ')}.`,
    )
    return
  }
  if (
    (grammar ?? scanStylesheet(`a{${property}:${value}}`)[0][0]?.[5]) === 2 &&
    !keywords.includes(value.toLowerCase())
  ) {
    report(
      'css-value',
      at,
      `"${value}" is invalid for "${name}".`,
      'Use a CSS value accepted by this property.',
    )
  }
}

export function checkStylesheet(
  source: string,
  offset: number,
  report: Report,
  shared: boolean,
  scanStylesheet: SourceParsers['scanStylesheet'],
) {
  const [declarations, , , syntax, errors] = scanStylesheet(source)
  const bytes = Buffer.from(source)
  const sourceOffset = (position: number) =>
    offset + bytes.toString('utf8', 0, position).length
  const reportByte: Report = (code, position, ...details) =>
    report(code, sourceOffset(position), ...details)
  if (errors.length) {
    const lines = source.split(/\r\n|[\r\n\f]/)
    const starts = [
      0,
      ...Array.from(
        source.matchAll(/\r\n|[\r\n\f]/g),
        ({ index, 0: eol }) => index + eol.length,
      ),
    ]
    for (const [line, column, message] of errors) {
      if (message.startsWith('invalid @ rule encountered:')) continue
      const lineText = lines[line] ?? ''
      const columnOffset = Buffer.from(lineText).toString(
        'utf8',
        0,
        Math.max(0, column - 1),
      ).length
      report('css-syntax', offset + (starts[line] ?? 0) + columnOffset, message)
    }
  }
  for (const [position, kind, name] of syntax) {
    const normalized = name.toLowerCase()
    if (kind === 0) {
      if (!atRules.has(normalized.replace(/^-webkit-/, '')))
        reportByte(
          'css-at-rule',
          position,
          `"@${name}" is ignored by One's native CSS engine.`,
          'Move this rule to web-only CSS.',
        )
    } else if (
      kind === 3 ||
      !(kind === 1 ? pseudoClasses : pseudoElements).has(normalized)
    ) {
      const selector = kind === 1 ? ':' + name : kind === 2 ? '::' + name : name
      reportByte(
        'css-selector',
        position,
        `"${selector}" is unavailable in One's native CSS engine.`,
        'Use a selector supported by the native cascade or move this rule to web-only CSS.',
      )
    }
  }
  for (const [name, start, valueStart, valueEnd, , grammar] of declarations) {
    // descriptor values use a separate grammar
    if (grammar === 0) continue
    const value = bytes
      .toString('utf8', valueStart, valueEnd)
      .replace(cssValueMargins, '')
    checkDeclaration(name, value, start, reportByte, shared, scanStylesheet, grammar)
  }
}
