export function maskSwiftCode(source: string, markLiterals = false): string {
  const chars = source.split('')
  const blank = (from: number, to: number): void => {
    for (let i = Math.max(0, from); i < Math.min(to, chars.length); i++)
      if (chars[i] !== '\n') chars[i] = ' '
  }
  // a literal is one expression, even when empty or interpolating a comma.
  const markLiteral = (open: number, close: number) => {
    if (markLiterals) {
      chars[open] = '('
      chars[close] = ')'
    }
  }
  const hashesAt = (at: number): number => {
    let end = at
    while (source[end] === '#') end++
    return end - at
  }
  const scanString = (quote: number, hashes: number): number => {
    const multiline = source.startsWith('"""', quote)
    let i = quote + (multiline ? 3 : 1)
    const keep: [number, number][] = []
    const quoteEnd = (at: number): boolean => {
      const mark = multiline ? '"""' : '"'
      return (
        source.startsWith(mark, at) &&
        source.startsWith('#'.repeat(hashes), at + mark.length)
      )
    }
    while (i < chars.length) {
      if (source[i] === '\\' && source.startsWith('#'.repeat(hashes), i + 1)) {
        const escaped = i + 1 + hashes
        if (source[escaped] === '(') {
          const codeStart = escaped + 1
          const codeEnd = scanCode(codeStart, true)
          keep.push([codeStart, codeEnd])
          i = codeEnd + 1
        } else {
          i = escaped + 1
        }
        continue
      }
      if (quoteEnd(i)) {
        const close = i + (multiline ? 3 : 1) + hashes
        let cursor = quote - hashes
        const ranges: [number, number][] = [...keep, [close, close]]
        for (const [from, to] of ranges)
          if (from > cursor) {
            blank(cursor, from)
            cursor = to
          } else cursor = Math.max(cursor, to)
        markLiteral(quote, i)
        return close
      }
      i++
    }
    blank(quote - hashes, chars.length)
    return chars.length
  }
  // an interpolation's `)` ends the scan only when no paren is open inside
  const scanCode = (i: number, nested: boolean): number => {
    let parens = 0
    while (i < chars.length) {
      const char = source[i]!
      if (char === '/' && source[i + 1] === '/') {
        const end = source.indexOf('\n', i)
        blank(i, end === -1 ? chars.length : end)
        i = end === -1 ? chars.length : end
        continue
      }
      if (char === '/' && source[i + 1] === '*') {
        let j = i + 2
        let depth = 1
        while (j < chars.length && depth > 0) {
          if (source.startsWith('/*', j)) {
            depth++
            j += 2
          } else if (source.startsWith('*/', j)) {
            depth--
            j += 2
          } else j++
        }
        blank(i, j)
        i = j
        continue
      }
      if (char === '#') {
        const hashes = hashesAt(i)
        const at = i + hashes
        if (source[at] === '"') {
          i = scanString(at, hashes)
          continue
        }
        if (hashes > 0 && source[at] === '/') {
          const mark = '#'.repeat(hashes)
          let j = at + 1
          while (
            j < chars.length &&
            !(source[j] === '/' && source.startsWith(mark, j + 1))
          )
            j++
          blank(i, j + 1 + hashes)
          if (j < chars.length) markLiteral(at, j)
          i = Math.min(chars.length, j + 1 + hashes)
          continue
        }
        i++
        continue
      }
      if (char === '"') {
        i = scanString(i, 0)
        continue
      }
      if (char === '(') parens++
      else if (char === ')') {
        if (nested && parens === 0) return i
        parens--
      }
      i++
    }
    return i
  }
  scanCode(0, false)
  return chars.join('')
}
