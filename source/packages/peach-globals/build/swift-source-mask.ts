function hasHashes(source: string, at: number, hashes: number): boolean {
  if (hashes === 0) return true
  if (at + hashes > source.length) return false
  for (let k = 0; k < hashes; k++) {
    if (source.charCodeAt(at + k) !== 35 /* '#' */) return false
  }
  return true
}

export function maskSwiftCode(source: string, markLiterals = false): string {
  const len = source.length
  if (len === 0) return source
  // Disjoint [from, to) ranges to blank (preserving '\n'), recorded as flat pairs.
  const spans: number[] = []
  let lastSpanEnd = 0
  let spansUnsorted = false
  // Optional literal delimiter overrides (flat [pos, charCode] pairs) when markLiterals is set.
  const marks: number[] = []
  let lastMarkPos = -1
  let marksUnsorted = false

  const blank = (from: number, to: number): void => {
    const a = from < 0 ? 0 : from
    const b = to > len ? len : to
    if (a >= b) return
    if (a < lastSpanEnd) spansUnsorted = true
    else lastSpanEnd = b
    spans.push(a, b)
  }
  // a literal is one expression, even when empty or interpolating a comma.
  const markLiteral = (open: number, close: number): void => {
    if (!markLiterals) return
    if (open <= lastMarkPos) marksUnsorted = true
    else lastMarkPos = open
    marks.push(open, 40 /* '(' */)
    if (close <= lastMarkPos) marksUnsorted = true
    else lastMarkPos = close
    marks.push(close, 41 /* ')' */)
  }
  const hashesAt = (at: number): number => {
    let end = at
    while (end < len && source.charCodeAt(end) === 35 /* '#' */) end++
    return end - at
  }
  const scanString = (quote: number, hashes: number): number => {
    const multiline =
      quote + 2 < len &&
      source.charCodeAt(quote) === 34 &&
      source.charCodeAt(quote + 1) === 34 &&
      source.charCodeAt(quote + 2) === 34
    const markLen = multiline ? 3 : 1
    let i = quote + markLen
    const spanMark = spans.length
    const markMark = marks.length
    const keep: number[] = []
    while (i < len) {
      const c = source.charCodeAt(i)
      if (c === 92 /* '\\' */ && hasHashes(source, i + 1, hashes)) {
        const escaped = i + 1 + hashes
        if (escaped < len && source.charCodeAt(escaped) === 40 /* '(' */) {
          const codeStart = escaped + 1
          const codeEnd = scanCode(codeStart, true)
          keep.push(codeStart, codeEnd)
          i = codeEnd + 1
        } else {
          i = escaped + 1
        }
        continue
      }
      if (
        c === 34 /* '"' */ &&
        (!multiline ||
          (i + 2 < len &&
            source.charCodeAt(i + 1) === 34 &&
            source.charCodeAt(i + 2) === 34)) &&
        hasHashes(source, i + markLen, hashes)
      ) {
        const close = i + markLen + hashes
        let cursor = quote - hashes
        for (let k = 0; k < keep.length; k += 2) {
          const from = keep[k]!
          const to = keep[k + 1]!
          if (from > cursor) {
            blank(cursor, from)
            cursor = to
          } else if (to > cursor) {
            cursor = to
          }
        }
        if (close > cursor) blank(cursor, close)
        markLiteral(quote, i)
        return close
      }
      i++
    }
    // Unterminated string: blank everything from quote - hashes to EOF (discarding inner edits).
    if (spans.length > spanMark) {
      spans.length = spanMark
      if (!spansUnsorted) lastSpanEnd = spanMark > 0 ? spans[spanMark - 1]! : 0
    }
    if (marks.length > markMark) {
      marks.length = markMark
      if (!marksUnsorted) lastMarkPos = markMark > 0 ? marks[markMark - 2]! : -1
    }
    blank(quote - hashes, len)
    return len
  }
  // an interpolation's `)` ends the scan only when no paren is open inside
  const scanCode = (i: number, nested: boolean): number => {
    let parens = 0
    while (i < len) {
      const ch = source.charCodeAt(i)
      if (ch === 47 /* '/' */) {
        const next = i + 1 < len ? source.charCodeAt(i + 1) : 0
        if (next === 47 /* '/' */) {
          const end = source.indexOf('\n', i + 2)
          const stop = end === -1 ? len : end
          blank(i, stop)
          i = stop
          continue
        }
        if (next === 42 /* '*' */) {
          let j = i + 2
          let depth = 1
          while (j < len && depth > 0) {
            const c = source.charCodeAt(j)
            if (c === 47 && j + 1 < len && source.charCodeAt(j + 1) === 42) {
              depth++
              j += 2
            } else if (c === 42 && j + 1 < len && source.charCodeAt(j + 1) === 47) {
              depth--
              j += 2
            } else {
              j++
            }
          }
          blank(i, j)
          i = j
          continue
        }
      } else if (ch === 35 /* '#' */) {
        const hashes = hashesAt(i)
        const at = i + hashes
        const atCh = at < len ? source.charCodeAt(at) : 0
        if (atCh === 34 /* '"' */) {
          i = scanString(at, hashes)
          continue
        }
        if (hashes > 0 && atCh === 47 /* '/' */) {
          let j = at + 1
          while (j < len) {
            if (source.charCodeAt(j) === 47 && hasHashes(source, j + 1, hashes)) break
            j++
          }
          const stop = j + 1 + hashes
          blank(i, stop)
          if (j < len) markLiteral(at, j)
          i = stop < len ? stop : len
          continue
        }
        i++
        continue
      } else if (ch === 34 /* '"' */) {
        i = scanString(i, 0)
        continue
      } else if (ch === 40 /* '(' */) {
        parens++
      } else if (ch === 41 /* ')' */) {
        if (nested && parens === 0) return i
        parens--
      }
      i++
    }
    return i
  }

  scanCode(0, false)
  if (spans.length === 0 && marks.length === 0) return source

  let orderedSpans = spans
  if (spansUnsorted) {
    const pairs: [number, number][] = []
    for (let k = 0; k < spans.length; k += 2) pairs.push([spans[k]!, spans[k + 1]!])
    pairs.sort((a, b) => a[0] - b[0])
    orderedSpans = new Array<number>(spans.length)
    for (let k = 0; k < pairs.length; k++) {
      orderedSpans[k * 2] = pairs[k]![0]
      orderedSpans[k * 2 + 1] = pairs[k]![1]
    }
  }

  let orderedMarks = marks
  if (marksUnsorted) {
    const pairs: [number, number][] = []
    for (let k = 0; k < marks.length; k += 2) pairs.push([marks[k]!, marks[k + 1]!])
    pairs.sort((a, b) => a[0] - b[0])
    orderedMarks = new Array<number>(marks.length)
    for (let k = 0; k < pairs.length; k++) {
      orderedMarks[k * 2] = pairs[k]![0]
      orderedMarks[k * 2 + 1] = pairs[k]![1]
    }
  }

  const parts: string[] = []
  // ordered spans can share the next newline, even across thousands of literals on a line.
  let newline = -1
  const appendBlank = (from: number, to: number) => {
    while (from < to) {
      if (newline < from) {
        newline = source.indexOf('\n', from)
        if (newline < 0) newline = len
      }
      const end = Math.min(newline, to)
      if (end > from) parts.push(' '.repeat(end - from))
      if (end === to) return
      parts.push('\n')
      from = end + 1
    }
  }
  let cursor = 0
  let mi = 0
  const mLen = orderedMarks.length
  for (let k = 0; k < orderedSpans.length; k += 2) {
    const from = orderedSpans[k]!
    const to = orderedSpans[k + 1]!
    if (from > cursor) parts.push(source.slice(cursor, from))
    let segStart = from > cursor ? from : cursor
    while (mi < mLen && orderedMarks[mi]! < to) {
      const mPos = orderedMarks[mi]!
      const mChar = orderedMarks[mi + 1] === 40 ? '(' : ')'
      mi += 2
      if (mPos < segStart) continue
      if (mPos > segStart) appendBlank(segStart, mPos)
      parts.push(mChar)
      segStart = mPos + 1
    }
    if (segStart < to) appendBlank(segStart, to)
    if (to > cursor) cursor = to
  }
  if (cursor < len) parts.push(source.slice(cursor))
  return parts.join('')
}
