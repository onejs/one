type ComponentBlock = {
  kind: 'component'
  offset: number
  source: string
  name: string
  attributes: string
  children?: string
}

export type MarkdownPart =
  | ComponentBlock
  | { kind: 'text'; offset: number; source: string }
  // preview: the complete lines so far, closed, so a streaming block can render as it grows
  | { kind: 'incomplete'; offset: number; source: string; preview?: string }

const openingTag = /^ {0,3}<([A-Z][\w.-]*)(?=[\s/>]|$)/
const closingTag = /^ {0,3}<\/([A-Z][\w.-]*)>[ \t\r]*$/
export const markdownFence = /^ {0,3}(`{3,}|~{3,})(.*)$/

export function closesMarkdownFence(marker: RegExpExecArray, open: string) {
  return marker[1][0] === open[0] && marker[1].length >= open.length && !marker[2].trim()
}

export function markdownTagDelimiter(
  source: string,
  start: number,
  delimiter: '>' | '}',
) {
  let quote = ''
  let braces = 0
  for (let at = start; at < source.length; at++) {
    const char = source[at]
    if (quote) {
      if (char === quote) quote = ''
      else if (char === '\\') at++
    } else if (char === '"' || char === "'") quote = char
    else if (char === '{') braces++
    else if (char === delimiter && braces === 0) return at
    else if (char === '}') braces--
  }
  return -1
}

export function splitMarkdownBlocks(source: string, startOffset = 0): MarkdownPart[] {
  const parts: MarkdownPart[] = []
  const open: { offset: number; name: string; attributes: string; bodyStart: number }[] =
    []
  let cursor = startOffset
  let fence = ''
  let settled: { end: number; fence: string; open: string[] } | undefined

  function textUntil(end: number) {
    if (end > cursor)
      parts.push({ kind: 'text', offset: cursor, source: source.slice(cursor, end) })
    cursor = end
  }

  function incomplete(at: number) {
    textUntil(at)
    const preview =
      settled && settled.end > at
        ? source.slice(at, settled.end).replace(/(?<!\n)$/, '\n') +
          (settled.fence ? `${settled.fence}\n` : '') +
          settled.open
            .map((name) => `</${name}>\n`)
            .reverse()
            .join('')
        : undefined
    parts.push({ kind: 'incomplete', offset: at, source: source.slice(at), preview })
  }

  function component(block: Omit<ComponentBlock, 'kind' | 'source'>, end: number) {
    if (open.length) return
    textUntil(block.offset)
    parts.push({ ...block, kind: 'component', source: source.slice(block.offset, end) })
    cursor = end
  }

  const tagLineEnd = /[ \t\r]*(?:\n|$)/y
  for (let offset = startOffset; offset < source.length; ) {
    const newline = source.indexOf('\n', offset)
    let next = newline === -1 ? source.length : newline + 1
    const line = source.slice(offset, newline === -1 ? next : newline)
    let tagLine = false
    const marker = markdownFence.exec(line.replace(/\r$/, ''))
    if (fence) {
      if (marker && closesMarkdownFence(marker, fence)) fence = ''
    } else if (marker) {
      fence = marker[1]
    } else {
      const start = openingTag.exec(line)
      if (start) {
        const attributeStart = offset + start[0].length
        const end = markdownTagDelimiter(source, attributeStart, '>')
        if (end === -1) {
          incomplete(open[0]?.offset ?? offset)
          return parts
        }
        tagLineEnd.lastIndex = end + 1
        if (tagLineEnd.test(source)) {
          next = tagLineEnd.lastIndex
          tagLine = true
          const selfClosing = source[end - 1] === '/'
          const attributes = source.slice(attributeStart, selfClosing ? end - 1 : end)
          const block = { offset, name: start[1], attributes }
          if (selfClosing) component(block, next)
          else open.push({ ...block, bodyStart: next })
        }
      } else if (open.length) {
        const close = closingTag.exec(line)
        const last = open[open.length - 1]
        if (close?.[1] === last.name) {
          tagLine = true
          open.pop()
          const { bodyStart, ...block } = last
          component({ ...block, children: source.slice(bodyStart, offset) }, next)
        }
      } else if (newline === -1 && /^ {0,3}<$/.test(line)) {
        textUntil(offset)
        parts.push({ kind: 'incomplete', offset, source: line })
        return parts
      }
    }
    offset = next
    settled =
      open.length && (tagLine || source[next - 1] === '\n')
        ? { end: next, fence, open: open.map((block) => block.name) }
        : open.length
          ? settled
          : undefined
  }

  if (open.length) {
    incomplete(open[0].offset)
  } else {
    textUntil(source.length)
  }
  return parts
}
