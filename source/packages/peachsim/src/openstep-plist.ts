export type PlistValue = string | PlistValue[] | { [key: string]: PlistValue }
export type PlistDict = { [key: string]: PlistValue }

export const isDict = (value: PlistValue | undefined): value is PlistDict =>
  typeof value === 'object' && value !== null && !Array.isArray(value)

export const str = (value: PlistValue | undefined): string | undefined =>
  typeof value === 'string' ? value : undefined

export const list = (value: PlistValue | undefined): string[] =>
  Array.isArray(value)
    ? value.filter((item): item is string => typeof item === 'string')
    : []

export function parseOpenStepPlist(text: string): PlistValue {
  return parseOpenStep(text, false)
}

export function parseOpenStepStrings(text: string): PlistDict {
  const table = parseOpenStep(text, true)
  if (isDict(table)) return table
  throw new Error('expected an OpenStep strings dictionary')
}

const extraEscapes = new Map([
  ['a', '\x07'],
  ['b', '\b'],
  ['f', '\f'],
  ['v', '\v'],
])

function parseOpenStep(text: string, strings: boolean): PlistValue {
  let i = 0
  const fail = (message: string): never => {
    const line = text.slice(0, i).split('\n').length
    throw new Error(
      `${strings ? 'strings table' : 'project.pbxproj'} line ${line}: ${message}`,
    )
  }
  const skip = () => {
    for (;;) {
      const ch = text[i]
      if (ch && /[\t-\r \u2028\u2029]/.test(ch)) i++
      else if (ch === '/' && text[i + 1] === '*') {
        const end = text.indexOf('*/', i + 2)
        if (end < 0) fail('unterminated comment')
        i = end + 2
      } else if (ch === '/' && text[i + 1] === '/') {
        i += 2
        while (i < text.length && !/[\n\r\u2028\u2029]/.test(text[i]!)) i++
      } else return
    }
  }
  const quoted = (quote: string): string => {
    i++
    let out = ''
    for (;;) {
      const ch = text[i++]
      if (ch === undefined) fail('unterminated string')
      if (ch === quote) return out
      if (ch !== '\\') {
        out += ch
        continue
      }
      const next = text[i++] ?? fail('unterminated escape')
      if (next === 'n') out += '\n'
      else if (next === 't') out += '\t'
      else if (next === 'r') out += '\r'
      else if (next === 'U') {
        const hex = text.slice(i, i + 4)
        if (!/^[0-9a-f]{4}$/i.test(hex)) fail('incomplete Unicode escape')
        out += String.fromCharCode(parseInt(hex, 16))
        i += 4
      } else if (strings && /^[0-7]$/.test(next)) {
        const rest = /^[0-7]{0,2}/.exec(text.slice(i, i + 2))?.[0] ?? ''
        const byte = parseInt(next + rest, 8) & 0xff
        // high octal bytes use the NeXTSTEP character set.
        if (byte >= 128) fail('NeXTSTEP octal escape')
        out += String.fromCharCode(byte)
        i += rest.length
      } else out += (strings && extraEscapes.get(next)) || next
    }
  }
  const string = (): string => {
    skip()
    const ch = text[i]
    if (ch === '"' || (strings && ch === "'")) return quoted(ch)
    const start = i
    const unquoted = strings ? /[A-Za-z0-9_$/.\-:]/ : /[A-Za-z0-9_$+/:.\-<>]/
    while (i < text.length && unquoted.test(text[i]!)) i++
    if (i === start) fail(`unexpected ${JSON.stringify(ch ?? 'end of file')}`)
    return text.slice(start, i)
  }
  const dictionary = (braced: boolean): PlistDict => {
    if (braced) i++
    const dict: PlistDict = Object.create(null)
    for (;;) {
      skip()
      if (braced ? text[i] === '}' : i === text.length) {
        if (braced) i++
        return dict
      }
      const key = strings ? string() : value()
      if (typeof key !== 'string') return fail('dictionary key is not a string')
      skip()
      // repeated keys keep their last value.
      if (text[i] === '=') {
        i++
        dict[key] = strings ? string() : value()
      } else if (strings && text[i] === ';') dict[key] = key
      else fail('expected =')
      skip()
      if (text[i++] !== ';') fail('expected ;')
    }
  }
  const value = (): PlistValue => {
    skip()
    const ch = text[i]
    if (ch === '{') return dictionary(true)
    if (ch === '(') {
      i++
      const list: PlistValue[] = []
      for (;;) {
        skip()
        if (text[i] === ')') {
          i++
          return list
        }
        list.push(value())
        skip()
        if (text[i] === ',') i++
        else if (text[i] !== ')') fail('expected , or )')
      }
    }
    return string()
  }
  if (text.startsWith('\uFEFF')) i = 1
  if (text.startsWith('// !$*UTF8*$!', i)) {
    const nl = text.indexOf('\n', i)
    i = nl < 0 ? text.length : nl + 1
  }
  skip()
  const root = strings ? dictionary(text[i] === '{') : value()
  skip()
  if (i !== text.length) fail('trailing content')
  return root
}
