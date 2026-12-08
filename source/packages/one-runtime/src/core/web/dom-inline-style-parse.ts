export type InlineDeclaration = { value: string; important: boolean }

// parses a css inline declaration list without pulling css-tree into native bundles.
export function parseInlineCssText(
  value: string,
  supports: (property: string, value: string) => boolean,
): Map<string, InlineDeclaration> {
  const next = new Map<string, InlineDeclaration>()
  const length = value.length
  let index = 0
  while (index < length) {
    let paren = 0
    let quote = ''
    let colon = -1
    const start = index
    while (index < length) {
      const ch = value[index]!
      if (quote) {
        if (ch === '\\') index++
        else if (ch === quote) quote = ''
        index++
        continue
      }
      if (ch === '/' && value[index + 1] === '*') {
        const end = value.indexOf('*/', index + 2)
        index = end < 0 ? length : end + 2
        continue
      }
      if (ch === '"' || ch === "'") {
        quote = ch
        index++
        continue
      }
      if (ch === '(') paren++
      else if (ch === ')' && paren > 0) paren--
      else if (ch === ':' && paren === 0 && colon < 0) colon = index
      else if (ch === ';' && paren === 0) break
      index++
    }
    const end = index
    if (index < length && value[index] === ';') index++
    if (colon <= start) continue
    const rawProperty = stripComments(value.slice(start, colon)).trim()
    if (!rawProperty) continue
    const property = rawProperty.startsWith('--')
      ? rawProperty
      : rawProperty.toLowerCase()
    let declValue = stripComments(value.slice(colon + 1, end)).trim()
    let important = false
    const match = /\s*!\s*important\s*$/i.exec(declValue)
    if (match) {
      important = true
      declValue = declValue.slice(0, match.index).trim()
    }
    if (!declValue || !supports(property, declValue)) continue
    if (!important && next.get(property)?.important) continue
    next.set(property, { value: declValue, important })
  }
  return next
}

function stripComments(text: string): string {
  if (!text.includes('/*')) return text
  let out = ''
  let quote = ''
  for (let i = 0; i < text.length; i++) {
    const ch = text[i]!
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < text.length) out += text[++i]!
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") {
      quote = ch
      out += ch
      continue
    }
    if (ch === '/' && text[i + 1] === '*') {
      const end = text.indexOf('*/', i + 2)
      if (end < 0) break
      i = end + 1
      continue
    }
    out += ch
  }
  return out
}
