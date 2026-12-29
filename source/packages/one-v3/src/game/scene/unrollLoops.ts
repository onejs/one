// writes out every `for` loop whose count is fixed and small. WebKit's WGSL compiler keeps such
// loops rolled, and a rolled loop held a lit pass to about half its frame rate on an M1; written
// out, the same shader runs at full rate. each pass of the body gets its own block with the counter
// as a constant, so the result is the loop's own arithmetic.

const maxPasses = 16
const number = String.raw`[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?[iuf]?`
const header = new RegExp(
  String.raw`\bfor\s*\(\s*var\s+(\w+)\s*(?::\s*([fiu]32)\s*)?=\s*(${number})\s*;\s*(\w+)\s*(<=|<|>=|>)\s*(${number})\s*;\s*(\w+)\s*(\+\+|--|[+-]=\s*${number})\s*\)\s*\{`,
  'g',
)

function literal(text: string): number {
  return Number(text.replace(/[iuf]$/, ''))
}

// preserve token boundaries and line numbers, including inside nested WGSL comments.
function withoutComments(code: string): string {
  const leading = /\/\/[^\r\n]*|\/\*/g
  const block = /\/\*|\*\/|\n/g
  let result = ''
  let start = 0
  for (let match; (match = leading.exec(code));) {
    result += code.slice(start, match.index)
    if (match[0] === '/*') {
      result += ' '
      block.lastIndex = leading.lastIndex
      let depth = 1
      while (depth) {
        const token = block.exec(code)?.[0]
        if (!token) return code
        if (token === '\n') result += '\n'
        else depth += token === '/*' ? 1 : -1
      }
      leading.lastIndex = block.lastIndex
    }
    start = leading.lastIndex
  }
  return result + code.slice(start)
}

// the closing brace that balances the one just before `open`
function blockEnd(code: string, open: number): number {
  let depth = 1
  for (let at = open; at < code.length; at++) {
    if (code[at] === '{') depth++
    else if (code[at] === '}' && --depth === 0) return at
  }
  return -1
}

function counterValues(
  kind: string,
  start: string,
  compare: string,
  limit: string,
  step: string,
): number[] | null {
  const round =
    kind === 'f32'
      ? Math.fround
      : kind === 'u32'
        ? (n: number) => n >>> 0
        : (n: number) => n | 0
  const end = round(literal(limit))
  const delta = step[1] === '=' ? literal(step.slice(2)) : 1
  const by = round(step[0] === '-' ? -delta : delta)
  const values: number[] = []
  for (let value = round(literal(start)); ; value = round(value + by)) {
    if (!Number.isFinite(value) || Object.is(value, -0)) return null
    const runs =
      compare === '<'
        ? value < end
        : compare === '<='
          ? value <= end
          : compare === '>'
            ? value > end
            : value >= end
    if (!runs) return values
    if (values.length === maxPasses) return null
    values.push(value)
  }
}

function unrollOnce(code: string, budget: number): string | null {
  let result = ''
  let start = 0
  for (const match of code.matchAll(header)) {
    const [whole, name, type, startText, compared, compare, limitText, stepped, step] =
      match
    if (compared !== name || stepped !== name) continue
    const open = match.index + whole.length
    const close = blockEnd(code, open)
    if (close < 0) continue
    const body = code.slice(open, close)
    // the innermost loops go first, and a body that leaves the loop early or moves its counter stays a loop
    if (/\bfor\s*\(|\bbreak\b|\bcontinue\b/.test(body)) continue
    if (
      new RegExp(
        String.raw`&[\s(]*\b${name}\b|\b${name}\b[\s)]*(?:=(?!=)|[+*/%&|^-]=|<<=|>>=|\+\+|--)`,
      ).test(body)
    )
      continue
    const kind =
      type ?? (startText.endsWith('u') ? 'u32' : /[.ef]/.test(startText) ? 'f32' : 'i32')
    const values = counterValues(kind, startText, compare, limitText, step)
    if (!values || values.length * body.length > budget) continue
    const suffix = kind === 'f32' ? 'f' : ''
    const passes = values.map(
      (value) => `{ let ${name}: ${kind} = ${value}${suffix};${body}}`,
    )
    result += code.slice(start, match.index) + passes.join('\n')
    start = close + 1
  }
  return start ? result + code.slice(start) : null
}

export function unrollLoops(code: string): string {
  if (!code.includes('for')) return code
  // cap nested expansion as well as the number of passes in any one loop.
  const budget = code.length * maxPasses
  const source = code.includes('//') || code.includes('/*') ? withoutComments(code) : code
  let current = source
  for (;;) {
    const next = unrollOnce(current, budget)
    if (next === null) return current === source ? code : current
    current = next
  }
}
