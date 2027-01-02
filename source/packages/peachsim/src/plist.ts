import { parseOpenStepPlist } from './openstep-plist'

export type PlistValue =
  | string
  | number
  | boolean
  | Date
  | Buffer
  | PlistObject
  | PlistArray

export type PlistObject = { [key: string]: PlistValue }
export type PlistArray = PlistValue[]

export interface ParseXmlPlistOptions {
  strict?: boolean
  onInteger?: (raw: string) => unknown
  onReal?: (raw: string) => unknown
}

const NAMED_ENTITIES: Record<string, string> = {
  amp: '&',
  lt: '<',
  gt: '>',
  quot: '"',
  apos: "'",
}

function decodeXmlEntities(text: string): string {
  if (!text.includes('&')) return text
  return text.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-zA-Z]+);/g, (full, entity: string) => {
    if (entity.startsWith('#x') || entity.startsWith('#X')) {
      const code = Number.parseInt(entity.slice(2), 16)
      return code >= 0 && code <= 0x10ffff ? String.fromCodePoint(code) : full
    }
    if (entity.startsWith('#')) {
      const code = Number.parseInt(entity.slice(1), 10)
      return code >= 0 && code <= 0x10ffff ? String.fromCodePoint(code) : full
    }
    return Object.hasOwn(NAMED_ENTITIES, entity) ? NAMED_ENTITIES[entity]! : full
  })
}

function escapeXmlText(text: string): string {
  return text.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
}

interface XmlElementNode {
  tag: string
  children: XmlElementNode[]
  text: string
}

function parseXmlDocument(input: string): XmlElementNode {
  const source = input.startsWith('\uFEFF') ? input.slice(1) : input
  const len = source.length
  let pos = 0

  const skipIgnorable = () => {
    while (pos < len) {
      while (pos < len && /\s/.test(source[pos]!)) pos++
      if (source.startsWith('<!--', pos)) {
        const end = source.indexOf('-->', pos + 4)
        if (end === -1) throw new Error('unterminated XML comment')
        pos = end + 3
        continue
      }
      if (source.startsWith('<?', pos)) {
        const end = source.indexOf('?>', pos + 2)
        if (end === -1) throw new Error('unterminated XML processing instruction')
        pos = end + 2
        continue
      }
      if (source.startsWith('<!DOCTYPE', pos)) {
        pos += 9
        let depth = 0
        let quote = ''
        while (pos < len) {
          const ch = source[pos]!
          pos++
          if (quote) {
            if (ch === quote) quote = ''
          } else if (ch === '"' || ch === "'") {
            quote = ch
          } else if (ch === '[') {
            depth++
          } else if (ch === ']') {
            depth = Math.max(0, depth - 1)
          } else if (ch === '>' && depth === 0) {
            break
          }
        }
        continue
      }
      break
    }
  }

  const readElement = (): XmlElementNode => {
    if (source[pos] !== '<') {
      throw new Error(`expected XML tag at offset ${pos}`)
    }
    pos++
    const nameStart = pos
    while (pos < len && /[^\s/>]/.test(source[pos]!)) pos++
    const tag = source.slice(nameStart, pos)
    if (!tag) throw new Error(`empty XML tag name at offset ${nameStart}`)

    // skip attributes until > or />
    let quote = ''
    let selfClosing = false
    while (pos < len) {
      const ch = source[pos]!
      if (quote) {
        pos++
        if (ch === quote) quote = ''
        continue
      }
      if (ch === '"' || ch === "'") {
        quote = ch
        pos++
        continue
      }
      if (ch === '/' && source[pos + 1] === '>') {
        selfClosing = true
        pos += 2
        break
      }
      if (ch === '>') {
        pos++
        break
      }
      pos++
    }
    if (selfClosing) {
      return { tag, children: [], text: '' }
    }

    const children: XmlElementNode[] = []
    let text = ''
    while (pos < len) {
      if (source.startsWith('<!--', pos)) {
        const end = source.indexOf('-->', pos + 4)
        if (end === -1) throw new Error('unterminated XML comment')
        pos = end + 3
        continue
      }
      if (source.startsWith('<![CDATA[', pos)) {
        const end = source.indexOf(']]>', pos + 9)
        if (end === -1) throw new Error('unterminated CDATA section')
        text += source.slice(pos + 9, end)
        pos = end + 3
        continue
      }
      if (source.startsWith('</', pos)) {
        pos += 2
        const closeStart = pos
        while (pos < len && /[^\s>]/.test(source[pos]!)) pos++
        const closeTag = source.slice(closeStart, pos)
        while (pos < len && /\s/.test(source[pos]!)) pos++
        if (source[pos] !== '>') throw new Error(`malformed closing tag </${closeTag}>`)
        pos++
        if (closeTag !== tag) {
          throw new Error(`mismatched XML closing tag </${closeTag}> for <${tag}>`)
        }
        return { tag, children, text }
      }
      if (source[pos] === '<') {
        children.push(readElement())
        continue
      }
      const nextTag = source.indexOf('<', pos)
      const end = nextTag === -1 ? len : nextTag
      text += decodeXmlEntities(source.slice(pos, end))
      pos = end
    }
    throw new Error(`unclosed XML tag <${tag}>`)
  }

  skipIgnorable()
  if (pos >= len) throw new Error('empty XML plist document')
  return readElement()
}

export function parseXmlPlist(source: string): PlistValue
export function parseXmlPlist(source: string, options: ParseXmlPlistOptions): unknown
export function parseXmlPlist(
  source: string,
  options: ParseXmlPlistOptions = {},
): unknown {
  const root = parseXmlDocument(source)
  if (root.tag !== 'plist') {
    throw new Error(`expected <plist> root element, got <${root.tag}>`)
  }
  if (options.strict && root.children.length !== 1) {
    throw new Error('<plist> element must contain exactly one root value')
  }

  const leafText = (node: XmlElementNode): string => {
    if (options.strict && node.children.length > 0) {
      throw new Error(`<${node.tag}> must not contain child elements`)
    }
    return node.text
  }

  const visit = (node: XmlElementNode): unknown => {
    switch (node.tag) {
      case 'dict': {
        const entries: [string, unknown][] = []
        if (options.strict && node.children.length % 2 !== 0) {
          throw new Error('<dict> must contain key/value pairs')
        }
        for (let i = 0; i < node.children.length; i += 2) {
          const keyNode = node.children[i]!
          if (keyNode.tag !== 'key') {
            throw new Error(`expected <key> in <dict>, got <${keyNode.tag}>`)
          }
          const key = leafText(keyNode)
          if (!options.strict && key === '__proto__') {
            throw new Error('unsupported plist dictionary key __proto__')
          }
          const value = node.children[i + 1]
          entries.push([key, value ? visit(value) : ''])
        }
        return Object.fromEntries(entries)
      }
      case 'array':
        return node.children.map(visit)
      case 'string':
        return leafText(node)
      case 'integer': {
        const raw = leafText(node).trim()
        if (options.onInteger) return options.onInteger(raw)
        if (!raw) throw new Error('empty <integer> element')
        return Number.parseInt(raw, 10)
      }
      case 'real': {
        const raw = leafText(node).trim()
        if (options.onReal) return options.onReal(raw)
        if (!raw) throw new Error('empty <real> element')
        return Number.parseFloat(raw)
      }
      case 'true':
        return true
      case 'false':
        return false
      case 'data':
        return Buffer.from(leafText(node).replace(/\s+/g, ''), 'base64')
      case 'date': {
        const raw = leafText(node).trim()
        const date = new Date(raw)
        if (options.strict && (!raw || Number.isNaN(date.getTime()))) {
          throw new Error(`invalid <date> element: ${raw}`)
        }
        return date
      }
      default:
        throw new Error(`unsupported plist element ${node.tag}`)
    }
  }

  return root.children.length === 1 ? visit(root.children[0]!) : root.children.map(visit)
}

export function parsePlist(source: string): PlistValue {
  return parseXmlPlist(source)
}

export function parsePlistSource(source: string): unknown {
  return parseXmlPlist(source)
}

function renderValue(value: unknown, indent: string): string | null {
  if (value === undefined || value === null) return null
  if (typeof value === 'string') {
    return `${indent}<string>${escapeXmlText(value)}</string>`
  }
  if (typeof value === 'boolean') {
    return `${indent}${value ? '<true/>' : '<false/>'}`
  }
  if (typeof value === 'number') {
    if (Number.isInteger(value) && !Object.is(value, -0)) {
      return `${indent}<integer>${value}</integer>`
    }
    return `${indent}<real>${value}</real>`
  }
  if (typeof value === 'bigint') return `${indent}<integer>${value}</integer>`
  if (value instanceof PlutilReal) {
    const real = value.value
    const text = Math.abs(real) >= 1e17 ? real.toExponential() : String(real)
    return `${indent}<real>${text}</real>`
  }
  if (value instanceof Date) {
    return `${indent}<date>${value.toISOString().replace(/\.\d{3}Z$/, 'Z')}</date>`
  }
  if (Buffer.isBuffer(value) || value instanceof Uint8Array) {
    const encoded = Buffer.from(value).toString('base64')
    return encoded ? `${indent}<data>${encoded}</data>` : `${indent}<data/>`
  }
  if (Array.isArray(value)) {
    const items = value
      .map((entry) => renderValue(entry, `${indent}  `))
      .filter((entry): entry is string => entry !== null)
    if (items.length === 0) return `${indent}<array/>`
    return `${indent}<array>\n${items.join('\n')}\n${indent}</array>`
  }
  if (typeof value === 'object') {
    const lines: string[] = []
    for (const [key, entry] of Object.entries(value)) {
      const rendered = renderValue(entry, `${indent}  `)
      if (rendered === null) continue
      lines.push(`${indent}  <key>${escapeXmlText(key)}</key>`)
      lines.push(rendered)
    }
    if (lines.length === 0) return `${indent}<dict/>`
    return `${indent}<dict>\n${lines.join('\n')}\n${indent}</dict>`
  }
  throw new Error(`unsupported plist value type: ${typeof value}`)
}

export function buildPlist(value: unknown, options?: { envelope?: boolean }): string {
  if (options?.envelope === false) {
    const body = renderValue(value, '')
    return body ? `${body}\n` : ''
  }
  return plistDocument(value)
}

export function plistReal(value: number): unknown {
  return new PlutilReal(value)
}

function plistDocument(value: unknown): string {
  const body = renderValue(value, '  ')
  return [
    '<?xml version="1.0" encoding="UTF-8"?>',
    '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">',
    '<plist version="1.0">',
    ...(body ? [body] : []),
    '</plist>',
    '',
  ].join('\n')
}

export { parsePlist as parse, buildPlist as build }

function isPlistContainer(value: PlistValue): value is PlistObject | PlistArray {
  return (
    typeof value === 'object' &&
    value !== null &&
    !(value instanceof Date) &&
    !Buffer.isBuffer(value)
  )
}

function unquotePlistBuddyValue(raw: string): string {
  const trimmed = raw.trim()
  if (
    trimmed.length >= 2 &&
    ((trimmed.startsWith("'") && trimmed.endsWith("'")) ||
      (trimmed.startsWith('"') && trimmed.endsWith('"')))
  ) {
    const inner = trimmed.slice(1, -1)
    return trimmed.startsWith('"')
      ? inner.replace(/\\(["\\])/g, '$1')
      : inner.replace(/\\(['\\])/g, '$1')
  }
  return trimmed
}

function parsePlistBuddyBool(raw: string): boolean {
  const normalized = unquotePlistBuddyValue(raw).toLowerCase()
  return normalized === 'true' || normalized === 'yes' || normalized === '1'
}

function parsePlistBuddyValue(type: string, raw?: string): PlistValue {
  switch (type.toLowerCase()) {
    case 'string':
      return raw === undefined ? '' : unquotePlistBuddyValue(raw)
    case 'bool':
      return raw === undefined ? false : parsePlistBuddyBool(raw)
    case 'integer':
      return raw === undefined ? 0 : Number.parseInt(unquotePlistBuddyValue(raw), 10)
    case 'real':
      return raw === undefined ? 0 : Number.parseFloat(unquotePlistBuddyValue(raw))
    case 'dict':
      return {}
    case 'array':
      return []
    default:
      throw new Error(`unsupported PlistBuddy type ${type}`)
  }
}

function splitPlistBuddyPath(rawPath: string): string[] {
  const stripped = rawPath.startsWith(':') ? rawPath.slice(1) : rawPath
  if (stripped === '') return []
  return stripped.split(':')
}

function resolvePlistParent(
  root: PlistValue,
  rawPath: string,
  createMissing = false,
): { container: PlistObject | PlistArray; key: string } {
  const keys = splitPlistBuddyPath(rawPath)
  if (keys.length === 0) throw new Error(`missing plist entry ${rawPath}`)
  let entry = root
  for (let index = 0; index < keys.length - 1; index++) {
    const key = keys[index]!
    const nextKey = keys[index + 1]!
    const nextIsIndex = nextKey === '' || /^\d+$/.test(nextKey)
    if (!isPlistContainer(entry)) throw new Error(`missing plist entry ${rawPath}`)
    if (Array.isArray(entry)) {
      const idx = key === '' ? entry.length : Number(key)
      if (!Number.isInteger(idx) || idx < 0)
        throw new Error(`missing plist entry ${rawPath}`)
      if (idx >= entry.length) {
        if (!createMissing || idx > entry.length)
          throw new Error(`missing plist entry ${rawPath}`)
        entry.push(nextIsIndex ? [] : {})
      }
      entry = entry[idx]!
    } else {
      if (!Object.hasOwn(entry, key)) {
        if (!createMissing) throw new Error(`missing plist entry ${rawPath}`)
        entry[key] = nextIsIndex ? [] : {}
      }
      entry = entry[key]!
    }
  }
  if (!isPlistContainer(entry)) throw new Error(`missing plist entry ${rawPath}`)
  return { container: entry, key: keys[keys.length - 1]! }
}

function nodeText(node: XmlElementNode): string {
  if (node.children.length === 0) return node.text
  return node.children.map(nodeText).join('')
}

interface XmlCursor {
  node: XmlElementNode
  siblings: XmlElementNode[]
  index: number
}

function collectDescendants(node: XmlElementNode, out: XmlCursor[]): void {
  for (let i = 0; i < node.children.length; i++) {
    const child = node.children[i]!
    out.push({ node: child, siblings: node.children, index: i })
    collectDescendants(child, out)
  }
}

function evaluateXmlXpath(source: string, rawExpr: string): string[] {
  const trimmed = rawExpr.trim()
  const stringFn = /^string\(([\s\S]+)\)$/.exec(trimmed)
  const expr = (stringFn ? stringFn[1]! : trimmed).trim()
  const root = parseXmlDocument(source)
  const rootCursor: XmlCursor = { node: root, siblings: [root], index: 0 }

  // tokenize xpath into (axis, step) pairs where axis is '/' or '//'
  const steps: { descendant: boolean; step: string }[] = []
  let i = 0
  while (i < expr.length) {
    let descendant = false
    if (expr.startsWith('//', i)) {
      descendant = true
      i += 2
    } else if (expr[i] === '/') {
      i += 1
    }
    const start = i
    let quote = ''
    let bracketDepth = 0
    while (i < expr.length) {
      const ch = expr[i]!
      if (quote) {
        if (ch === quote) quote = ''
      } else if (ch === '"' || ch === "'") {
        quote = ch
      } else if (ch === '[') {
        bracketDepth++
      } else if (ch === ']') {
        bracketDepth = Math.max(0, bracketDepth - 1)
      } else if (ch === '/' && bracketDepth === 0) {
        break
      }
      i++
    }
    const step = expr.slice(start, i)
    if (step) steps.push({ descendant, step })
  }

  let current: XmlCursor[] = [
    { node: { tag: '', children: [root], text: '' }, siblings: [], index: 0 },
  ]
  for (const { descendant, step } of steps) {
    if (step === 'text()') continue
    const match = /^(?:(following-sibling)::)?([^[]+)(?:\[(.+)\])?$/.exec(step)
    if (!match) throw new Error(`unsupported xmllint xpath step ${step}`)
    const [, axis, tag, predicate] = match
    const next: XmlCursor[] = []
    for (const cursor of current) {
      const candidates: XmlCursor[] = []
      if (axis === 'following-sibling') {
        for (let s = cursor.index + 1; s < cursor.siblings.length; s++) {
          candidates.push({
            node: cursor.siblings[s]!,
            siblings: cursor.siblings,
            index: s,
          })
        }
      } else if (descendant) {
        if (cursor.node.tag === '') candidates.push(rootCursor)
        collectDescendants(cursor.node.tag === '' ? root : cursor.node, candidates)
      } else {
        for (let c = 0; c < cursor.node.children.length; c++) {
          candidates.push({
            node: cursor.node.children[c]!,
            siblings: cursor.node.children,
            index: c,
          })
        }
      }
      let matched = candidates.filter((c) => tag === '*' || c.node.tag === tag)
      if (predicate) {
        const eq = /^(?:\.|text\(\))\s*=\s*["']([^"']*)["']$/.exec(predicate.trim())
        const pos = /^\d+$/.exec(predicate.trim())
        if (eq) {
          matched = matched.filter((c) => nodeText(c.node) === eq[1])
        } else if (pos) {
          const oneBased = Number.parseInt(pos[0], 10)
          matched =
            oneBased >= 1 && oneBased <= matched.length ? [matched[oneBased - 1]!] : []
        } else {
          throw new Error(`unsupported xmllint xpath predicate [${predicate}]`)
        }
      }
      next.push(...matched)
    }
    current = next
  }

  if (stringFn) {
    return [current.length > 0 ? nodeText(current[0]!.node) : '']
  }
  return current.map((c) => nodeText(c.node))
}

// plutil keeps `1.0` a float and every integer exact, so its numbers are bigints and these.
export class PlutilReal {
  constructor(readonly value: number) {}
}

// plutil tells xml, json and openstep text apart by their contents.
function parsePlutilInput(source: string): unknown {
  if (/^\s*</.test(source))
    return parseXmlPlist(source, {
      onInteger: (raw) => BigInt(raw),
      onReal: (raw) => new PlutilReal(Number.parseFloat(raw)),
    })
  try {
    return JSON.parse(source, (_key, value: unknown, context?: { source?: string }) => {
      if (typeof value !== 'number') return value
      const raw = context?.source ?? String(value)
      return /[.eE]/.test(raw) ? new PlutilReal(value) : BigInt(raw)
    })
  } catch (error) {
    if (!(error instanceof SyntaxError)) throw error
    return parseOpenStepPlist(source)
  }
}

function plutilType(value: unknown): string {
  if (Array.isArray(value)) return 'array'
  if (typeof value === 'string') return 'string'
  if (typeof value === 'boolean') return 'bool'
  if (typeof value === 'bigint') return 'integer'
  if (value instanceof PlutilReal) return 'float'
  if (value instanceof Date) return 'date'
  return Buffer.isBuffer(value) ? 'data' : 'dictionary'
}

// `raw` prints a scalar as text, an array's length and a dictionary's keys (RAN: macOS 27.2).
function plutilRaw(value: unknown): string {
  if (Array.isArray(value)) return String(value.length)
  if (value instanceof PlutilReal)
    return Math.abs(value.value) < 1e21
      ? value.value.toFixed(6)
      : `${BigInt(value.value)}.000000`
  if (value instanceof Date) return value.toISOString().replace(/\.\d+Z$/, 'Z')
  if (Buffer.isBuffer(value)) return value.toString('base64')
  return typeof value === 'object' && value
    ? Object.keys(value).sort().join('\n')
    : String(value)
}

function plutilJson(value: unknown): string {
  if (Array.isArray(value)) return `[${value.map(plutilJson).join(',')}]`
  if (typeof value === 'bigint') return String(value)
  if (value instanceof PlutilReal) return JSON.stringify(value.value)
  if (value instanceof Date || Buffer.isBuffer(value))
    throw new Error('Invalid object in plist for JSON format')
  if (typeof value === 'object' && value)
    return `{${Object.entries(value)
      .map(([key, entry]) => `${JSON.stringify(key)}:${plutilJson(entry)}`)
      .join(',')}}`
  return JSON.stringify(value)
}

function plutilEntry(root: unknown, keyPath: string): unknown {
  let entry = root
  for (const key of keyPath
    .split(/(?<!\\)\./)
    .map((part) => part.replaceAll('\\.', '.'))) {
    if (Array.isArray(entry)) entry = /^\d+$/.test(key) ? entry[Number(key)] : undefined
    else if (typeof entry === 'object' && entry && plutilType(entry) === 'dictionary')
      entry = Object.entries(entry).find(([name]) => name === key)?.[1]
    else entry = undefined
  }
  if (entry === undefined || entry === null)
    throw new Error(
      `Could not extract value, error: No value at that key path or invalid key path: ${keyPath}`,
    )
  return entry
}

const holdsNull = (value: unknown): boolean =>
  value === null ||
  (/^(?:array|dictionary)$/.test(plutilType(value)) &&
    Object.values(Object(value)).some(holdsNull))

function plutilText(value: unknown, format: string, newline: boolean): string {
  if (format === 'raw') return plutilRaw(value) + (newline ? '\n' : '')
  if (format === 'xml1') {
    if (holdsNull(value))
      throw new Error('Invalid object in plist for property list format')
    return plistDocument(value)
  }
  if (!/^(?:array|dictionary)$/.test(plutilType(value)))
    throw new Error('Invalid object in plist for JSON format')
  return plutilJson(value)
}

/** `plutil -convert xml1|json` and `plutil -extract keypath raw|xml1|json [-expect type] [-n]`,
 *  each `[-r] [-o output] [--] file`, with `-` for the standard streams. */
export function runPlutil(args: readonly string[], read: (file: string) => string) {
  let format: string | undefined
  let output: string | undefined
  let keyPath: string | undefined
  let expected: string | undefined
  let newline = true
  let index = 0
  for (; args[index]?.startsWith('-') && args[index] !== '-'; index++) {
    const flag = args[index]
    if (flag === '--') {
      index++
      break
    }
    if (flag === '-convert') format = args[++index]
    else if (flag === '-extract') {
      keyPath = args[++index]
      format = args[++index]
    } else if (flag === '-expect') expected = args[++index]
    else if (flag === '-n') newline = false
    else if (flag === '-o') output = args[++index]
    else if (flag === '-s' && (format !== undefined || keyPath !== undefined)) continue
    else if (flag !== '-r') throw new Error(`unsupported plutil option ${flag}`)
  }
  const [file, ...rest] = args.slice(index)
  const raw = keyPath !== undefined && format === 'raw'
  if (
    !format ||
    (format !== 'xml1' && format !== 'json' && !raw) ||
    !file ||
    rest.length > 0
  )
    throw new Error(`unsupported plutil command ${args.join(' ')}`)
  try {
    const root = parsePlutilInput(read(file))
    const value = keyPath === undefined ? root : plutilEntry(root, keyPath)
    if (expected !== undefined && plutilType(value) !== expected)
      throw new Error(
        `Value at [${keyPath}] expected to be ${expected} but is ${plutilType(value)}`.replace(
          /\bbool\b/g,
          'boolean',
        ),
      )
    // raw never rewrites its input.
    return {
      file,
      output: raw ? (output ?? '-') : output,
      text: plutilText(value, format, newline),
    }
  } catch (error) {
    throw new Error(`${file}: ${error instanceof Error ? error.message : error}`, {
      cause: error,
    })
  }
}

// PlistBuddy Print/Add/Set/Delete over colon-separated dictionary keys and array indices,
// plus `xmllint --xpath <expr>` fallback on Linux hosts without libxml2-utils.
export function runPlistBuddy(
  source: string,
  args: string[],
): { output: string[]; xml?: string } {
  const xpathIndex = args.indexOf('--xpath')
  if (xpathIndex !== -1) {
    const expr = args[xpathIndex + 1]
    if (!expr) throw new Error('xmllint --xpath requires an expression')
    return { output: evaluateXmlXpath(source, expr) }
  }
  const root = parsePlist(source)
  const output: string[] = []
  let mutated = false
  for (let i = 0; i < args.length; i += 2) {
    const command = (args[i + 1] ?? '').trim()
    if (args[i] !== '-c' || !command)
      throw new Error(`unsupported PlistBuddy command ${command}`)
    const print = /^print(?:\s+([^\s]+))?$/i.exec(command)
    if (print) {
      const target = print[1]
      let entry: PlistValue = root
      if (target && target !== ':') {
        const { container, key } = resolvePlistParent(root, target)
        if (!Object.hasOwn(container, key))
          throw new Error(`missing plist entry ${target}`)
        entry = Array.isArray(container) ? container[Number(key)]! : container[key]!
      }
      output.push(
        typeof entry === 'string' ||
          typeof entry === 'number' ||
          typeof entry === 'boolean'
          ? String(entry)
          : JSON.stringify(entry),
      )
      continue
    }
    const add = /^add\s+([^\s]+)\s+([^\s]+)(?:\s+(.*))?$/i.exec(command)
    if (add) {
      const { container, key } = resolvePlistParent(root, add[1]!, true)
      const value = parsePlistBuddyValue(add[2]!, add[3])
      if (Array.isArray(container)) {
        const idx = key === '' ? container.length : Number(key)
        if (!Number.isInteger(idx) || idx < 0)
          throw new Error(`missing plist entry ${add[1]}`)
        container.splice(idx, 0, value)
      } else {
        if (Object.hasOwn(container, key))
          throw new Error(`plist entry already exists ${add[1]}`)
        container[key] = value
      }
      mutated = true
      continue
    }
    const set = /^set\s+([^\s]+)(?:\s+(.*))?$/i.exec(command)
    if (set) {
      const { container, key } = resolvePlistParent(root, set[1]!)
      if (!Object.hasOwn(container, key)) throw new Error(`missing plist entry ${set[1]}`)
      const current = Array.isArray(container) ? container[Number(key)]! : container[key]!
      const raw = set[2] ?? ''
      const next: PlistValue =
        typeof current === 'boolean'
          ? parsePlistBuddyBool(raw)
          : typeof current === 'number'
            ? Number(unquotePlistBuddyValue(raw))
            : typeof current === 'string'
              ? unquotePlistBuddyValue(raw)
              : (() => {
                  throw new Error(`expected scalar at ${set[1]}`)
                })()
      if (Array.isArray(container)) container[Number(key)] = next
      else container[key] = next
      mutated = true
      continue
    }
    const del = /^delete\s+([^\s]+)$/i.exec(command)
    if (del) {
      const { container, key } = resolvePlistParent(root, del[1]!)
      if (!Object.hasOwn(container, key)) throw new Error(`missing plist entry ${del[1]}`)
      if (Array.isArray(container)) container.splice(Number(key), 1)
      else delete container[key]
      mutated = true
      continue
    }
    throw new Error(`unsupported PlistBuddy command ${command}`)
  }
  return mutated ? { output, xml: buildPlist(root) } : { output }
}

const defaultsType = (flag: string | undefined) =>
  /^-(string|int|integer|float|bool|boolean|array|array-add|dict|dict-add)$/.exec(
    flag ?? '',
  )?.[1]

/** macOS's `defaults read|write|delete` on a plist named by its absolute path, with or without
 *  the extension. an app's own domain is empty here, and a write to one goes nowhere. */
export function runDefaults(
  args: readonly string[],
  file: {
    read: (path: string) => string | undefined
    write: (path: string, text: string) => void
  },
): string {
  const [command, domain, key, ...rest] = args
  if (!domain || !command || !/^(?:read|write|delete)$/.test(command))
    throw new Error(`unsupported defaults command ${args.join(' ')}`)
  const path = domain.endsWith('.plist') ? domain : `${domain}.plist`
  const source = domain.startsWith('/') ? file.read(path) : undefined
  const root: unknown = source === undefined ? {} : parsePlutilInput(source)
  if (plutilType(root) !== 'dictionary') throw new Error(`Domain '${domain}' not found.`)
  const entries = new Map<string, unknown>(Object.entries(Object(root)))
  if (command === 'write') {
    const type = defaultsType(rest[0])
    const values = type ? rest.slice(1) : rest
    const [value] = values
    if (!key || (value === undefined && !/^(?:array|dict)/.test(type ?? '')))
      throw new Error('Rep argument is not a dictionary\nDefaults have not been changed.')
    const held = entries.get(key)
    if (type?.startsWith('array'))
      entries.set(key, [
        ...(type === 'array-add' && Array.isArray(held) ? held : []),
        ...values,
      ])
    else if (type?.startsWith('dict')) {
      const pairs = values.flatMap((name, at) =>
        at % 2 ? [] : [[name, values[at + 1] ?? '']],
      )
      const kept =
        type === 'dict-add' && plutilType(held) === 'dictionary' ? Object(held) : {}
      entries.set(key, { ...kept, ...Object.fromEntries(pairs) })
    } else if (type?.startsWith('int')) entries.set(key, BigInt(value ?? 0))
    else if (type === 'float')
      entries.set(key, new PlutilReal(Number.parseFloat(value ?? '')))
    else if (type?.startsWith('bool'))
      entries.set(key, /^(?:yes|true|1)$/i.test(value ?? ''))
    else if (!type && /^\s*[<{(]/.test(value ?? ''))
      entries.set(
        key,
        parsePlutilInput(
          /^\s*<(?![?!]|plist)/.test(value ?? '')
            ? `<plist>${value}</plist>`
            : (value ?? ''),
        ),
      )
    else entries.set(key, value)
  } else {
    if (source === undefined) throw new Error(`Domain '${domain}' not found.`)
    if (!key) throw new Error(`unsupported defaults command ${args.join(' ')}`)
    const held = entries.get(key)
    if (held === undefined)
      throw new Error(`Could not find key '${key}' in domain '${domain}'.`)
    if (command === 'read') {
      if (/^(?:array|dictionary|data)$/.test(plutilType(held)))
        throw new Error(`unsupported defaults read of a ${plutilType(held)}`)
      if (typeof held === 'boolean') return held ? '1\n' : '0\n'
      return `${held instanceof PlutilReal ? held.value : plutilRaw(held)}\n`
    }
    entries.delete(key)
  }
  if (domain.startsWith('/')) file.write(path, plistDocument(Object.fromEntries(entries)))
  return ''
}
