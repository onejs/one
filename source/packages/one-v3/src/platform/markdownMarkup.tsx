import { createElement, isValidElement, type ReactNode } from 'react'
import { closesMarkdownFence, markdownFence as fence } from './markdownBlocks'

type Image = {
  url: string
  alt: string
  title?: string
  align?: 'left' | 'right'
  width?: string
}
type Inline = string | ReactNode | Image
type Destination = { url: string; title?: string }

const entities = new Map([
  ['amp', '&'],
  ['lt', '<'],
  ['gt', '>'],
  ['quot', '"'],
  ['apos', "'"],
  ['nbsp', '\u00a0'],
  ['copy', '©'],
  ['reg', '®'],
  ['hellip', '…'],
  ['mdash', '—'],
  ['ndash', '–'],
  ['trade', '™'],
])

function decode(text: string) {
  return text.replace(/&(#(?:x[\da-f]+|\d+)|[a-z][\da-z]+);/gi, (raw, entity: string) => {
    if (entity[0] !== '#') return entities.get(entity) ?? raw
    const point =
      entity[1].toLowerCase() === 'x'
        ? Number.parseInt(entity.slice(2), 16)
        : Number(entity.slice(1))
    return point && point <= 0x10ffff && (point < 0xd800 || point > 0xdfff)
      ? String.fromCodePoint(point)
      : '\uFFFD'
  })
}

const unescape = (text: string) => decode(text.replace(/\\([!-/:-@\[-`{-~])/g, '$1'))

function safeURL(text: string) {
  const url = unescape(text)
  const scheme = /^([a-z][a-z0-9+.-]*):/i.exec(url.replace(/[\u0000-\u0020]+/g, ''))
  if (!scheme || /^(?:https?|mailto|tel|ftp|file)$/i.test(scheme[1])) return url
}

function destination(text: string): Destination | undefined {
  const match =
    /^\s*(?:<([^<>\n]*)>|(\S*?))(?:[ \t]+(?:"([^"]*)"|'([^']*)'|\(([^)]*)\)))?\s*$/.exec(
      text,
    )
  if (!match) return
  const url = safeURL(match[1] ?? match[2])
  if (url !== undefined) return { url, title: match[3] ?? match[4] ?? match[5] }
}

function closeDelimiter(text: string, start: number, opening: string, closing: string) {
  let nesting = 1
  for (let index = start + 1; index < text.length; index++) {
    if (text[index] === '\\') index++
    else if (text[index] === opening) nesting++
    else if (text[index] === closing && --nesting === 0) return index
  }
  return -1
}

export function headingText(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') return String(node)
  if (Array.isArray(node)) return node.map(headingText).join('')
  if (isValidElement<{ children?: ReactNode; alt?: string }>(node)) {
    return node.type === 'img' ? (node.props.alt ?? '') : headingText(node.props.children)
  }
  return ''
}

export function headingSlug(title: string) {
  return title
    .trim()
    .toLowerCase()
    .replace(/[^\p{L}\p{N}\p{M}_\s-]/gu, '')
    .replace(/\s/g, '-')
}

const heading = /^ {0,3}(#{1,6})(?:[ \t]+|$)(.*)$/
const rule = /^ {0,3}(?:(?:\*[ \t]*){3,}|(?:-[ \t]*){3,}|(?:_[ \t]*){3,})$/
const quote = /^ {0,3}>[ \t]?/
const list = /^( {0,3})([*+-]|\d{1,9}[.)])([ \t]+|$)(.*)$/
const tableDivider = /^ {0,3}\|?\s*:?-+:?\s*(?:\|\s*:?-+:?\s*)*\|?\s*$/
const reference = /^ {0,3}\[([^\]]+)\]:\s*(.*)$/
const referenceKey = (label: string) => label.trim().replace(/\s+/g, ' ').toLowerCase()
const tableCells = (line: string) =>
  line
    .trim()
    .replace(/^\||(?<!\\)\|$/g, '')
    .split(/(?<!\\)\|/)
    .map((cell) => cell.trim())

type MarkdownChunk = {
  offset: number
  source: string
}

// splits a document into independent top-level blocks at blank lines outside
// fenced code blocks so streaming markdown only re-parses the open tail block.
// falls back to a single chunk if reference link definitions are present.
export function splitMarkdownChunks(source: string): MarkdownChunk[] {
  const normalized = source.toWellFormed().replace(/\r\n?/g, '\n')
  if (!normalized) return []
  const lines = normalized.split('\n')
  const lineOffsets: number[] = []
  let pos = 0
  let openFence: string | undefined
  for (let i = 0; i < lines.length; i++) {
    lineOffsets.push(pos)
    pos += lines[i]!.length + 1
    const line = lines[i]!
    const marker = fence.exec(line)
    if (openFence) {
      if (marker && closesMarkdownFence(marker, openFence)) openFence = undefined
      continue
    }
    if (marker) {
      openFence = marker[1]
      continue
    }
    if (reference.test(line)) {
      return [{ offset: 0, source: normalized }]
    }
  }

  const chunks: MarkdownChunk[] = []
  let chunkStart = -1
  let chunkKind: 'plain' | 'list' | 'quote' = 'plain'
  openFence = undefined

  const pushChunk = (endLine: number) => {
    if (chunkStart < 0 || endLine <= chunkStart) return
    const startOffset = lineOffsets[chunkStart]!
    const endOffset =
      endLine < lines.length ? lineOffsets[endLine]! - 1 : normalized.length
    chunks.push({ offset: startOffset, source: normalized.slice(startOffset, endOffset) })
    chunkStart = -1
    chunkKind = 'plain'
  }

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i]!
    const marker = fence.exec(line)
    if (openFence) {
      if (marker && closesMarkdownFence(marker, openFence)) openFence = undefined
      continue
    }
    if (!line.trim()) {
      if (chunkStart < 0) continue
      let next = i + 1
      while (next < lines.length && !lines[next]!.trim()) next++
      if (next >= lines.length) {
        pushChunk(i)
        break
      }
      const nextLine = lines[next]!
      const continues =
        /^(?: {2,}|\t)/.test(nextLine) ||
        (chunkKind === 'list' && list.test(nextLine)) ||
        (chunkKind === 'quote' && quote.test(nextLine))
      if (!continues) {
        pushChunk(i)
        i = next - 1
      }
      continue
    }
    if (chunkStart < 0) {
      chunkStart = i
      chunkKind = list.test(line) ? 'list' : quote.test(line) ? 'quote' : 'plain'
    }
    if (marker) openFence = marker[1]
  }
  if (chunkStart >= 0) pushChunk(lines.length)
  return chunks
}

export function markdownMarkup(
  source: string,
  streaming: boolean,
  image: (value: Image, key: number) => ReactNode,
  renderCode?: (source: string, language: string | undefined, live: boolean) => ReactNode,
): ReactNode[] {
  const references = new Map<string, Destination>()
  const lines = source.toWellFormed().replace(/\r\n?/g, '\n').split('\n')
  let referenceFence: string | undefined
  for (let index = 0; index < lines.length; index++) {
    const line = lines[index]
    const marker = fence.exec(line)
    if (referenceFence) {
      if (marker && closesMarkdownFence(marker, referenceFence))
        referenceFence = undefined
      continue
    }
    if (marker) {
      referenceFence = marker[1]
      continue
    }
    const match = reference.exec(line)
    const target = match && destination(match[2])
    if (!match || !target) continue
    const key = referenceKey(match[1])
    if (!references.has(key)) references.set(key, target)
    lines[index] = ''
  }

  function isImage(node: Inline): node is Image {
    return typeof node === 'object' && node !== null && 'url' in node
  }

  function fadeTextChunk(text: string, prefix: string): ReactNode {
    if (!text) return text
    const parts: ReactNode[] = []
    const wordRe = /\s*\S+\s*/g
    let last = 0
    for (let m = wordRe.exec(text); m; m = wordRe.exec(text)) {
      if (m.index > last) parts.push(text.slice(last, m.index))
      parts.push(
        <span key={`${prefix}:${m.index}`} className="one-md-word">
          {m[0]}
        </span>,
      )
      last = wordRe.lastIndex
    }
    if (last < text.length) parts.push(text.slice(last))
    return parts.length === 1 ? parts[0] : parts
  }

  function renderInline(nodes: Inline[], animateWords = false) {
    return nodes.map((node, key) => {
      if (isImage(node)) {
        return image(node, key)
      }
      if (animateWords && typeof node === 'string') {
        return fadeTextChunk(node, `w${key}`)
      }
      return node
    })
  }

  const inlineToken =
    /\\[!-/:-@\[-`{-~]|&(?:#[\da-z]+|[a-z][\da-z]+);|`+|!?\[|<|\*+|_+|~~| {2,}\n|\\\n|(?:https?:\/\/|www\.)[^\s<>]+|[\w.+-]+@[\w.-]+\.[a-z]{2,}/gi

  function inline(text: string, live = false, depth = 0, links = true): Inline[] {
    if (depth > 32) return [text]
    const nodes: Inline[] = []
    const tokens = new RegExp(inlineToken)
    let cursor = 0
    for (let match = tokens.exec(text); match; match = tokens.exec(text)) {
      const token = match[0]
      const at = match.index
      let end = tokens.lastIndex
      let node: Inline = token
      const key = at
      if (token.endsWith('\n')) node = <br key={key} />
      else if (token[0] === '\\') node = token.slice(1)
      else if (token[0] === '&') node = decode(token)
      else if (token[0] === '`') {
        const tail = new RegExp('(?<!`)' + token + '(?!`)').exec(text.slice(end))
        if (tail || live) {
          const close = tail ? end + tail.index : text.length
          const code = text
            .slice(end, close)
            .replaceAll('\n', ' ')
            .replace(/^ (.*\S.*) $/, '$1')
          end = tail ? close + token.length : text.length
          node = (
            <code key={key} className={live ? 'one-md-word' : undefined}>
              {code}
            </code>
          )
        }
      } else if (token === '[' || token === '![') {
        const labelEnd = closeDelimiter(text, end - 1, '[', ']')
        const label = labelEnd < 0 ? '' : text.slice(end, labelEnd)
        if (labelEnd >= 0) {
          const next = text[labelEnd + 1]
          let target: Destination | undefined
          if (next === '(') {
            const last = closeDelimiter(text, labelEnd + 1, '(', ')')
            if (last >= 0) {
              target = destination(text.slice(labelEnd + 2, last))
              if (!target) node = unescape(label)
              end = last + 1
            } else if (live && token === '![') end = text.length
          } else {
            const ref =
              next === '[' ? /^\[([^\]]*)\]/.exec(text.slice(labelEnd + 1)) : undefined
            target = references.get(referenceKey(ref?.[1] || label))
            if (target) end = labelEnd + 1 + (ref?.[0].length ?? 0)
          }
          if (target && token === '![') node = { ...target, alt: unescape(label) }
          else if (target && links)
            node = (
              <a key={key} href={target.url} title={target.title}>
                {renderInline(inline(label, false, depth + 1, false))}
              </a>
            )
          else if (live && token === '![' && end === text.length) node = ''
        } else if (live && token === '![') {
          node = ''
          end = text.length
        }
      } else if (token === '<') {
        const rawImage = /^<img\b((?:"[^"]*"|'[^']*'|[^"'>])*)>/i.exec(text.slice(at))
        const bare = /^<([^\s<>]+)>/.exec(text.slice(at))
        if (rawImage) {
          const attributes = Object.fromEntries(
            Array.from(
              rawImage[1].matchAll(/([\w:-]+)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+))/g),
              ([, name, double, single, bare]) => [
                name.toLowerCase(),
                double ?? single ?? bare,
              ],
            ),
          )
          const url = attributes.src && safeURL(attributes.src)
          const align =
            attributes.align === 'left' || attributes.align === 'right'
              ? attributes.align
              : undefined
          const width = /^\d+(?:\.\d+)?%?$/.test(attributes.width)
            ? attributes.width
            : undefined
          node = url
            ? { url, alt: unescape(attributes.alt ?? ''), align, width }
            : unescape(attributes.alt ?? '')
          end = at + rawImage[0].length
        } else if (live && /^<img\b/i.test(text.slice(at))) {
          node = ''
          end = text.length
        } else if (
          bare &&
          links &&
          /^(?:[a-z][a-z\d+.-]*:|[^@]+@[^@]+$)/i.test(bare[1])
        ) {
          const label = bare[1]
          const url = safeURL(label.includes(':') ? label : 'mailto:' + label)
          if (url)
            node = (
              <a key={key} href={url}>
                {label}
              </a>
            )
          else node = label
          end = at + bare[0].length
        }
      } else if (/^[*_~]/.test(token)) {
        const wordUnderscore =
          token[0] === '_' && /[\p{L}\p{N}]/u.test(text[at - 1] ?? '')
        if (!wordUnderscore && /\S/.test(text[end] ?? '')) {
          const finder = new RegExp(
            '(?<=\\S)' +
              token.replaceAll('*', '\\*') +
              (token[0] === '_' ? '(?![\\p{L}\\p{N}_])' : ''),
            'gu',
          )
          finder.lastIndex = end
          const tail = finder.exec(text)
          if (tail || live) {
            const close = tail?.index ?? text.length
            const children = renderInline(
              inline(text.slice(end, close), false, depth + 1, links),
              live,
            )
            end = tail ? close + token.length : text.length
            node =
              token[0] === '~' ? (
                <del key={key}>{children}</del>
              ) : token.length === 1 ? (
                <em key={key}>{children}</em>
              ) : (
                <strong key={key}>
                  {token.length === 3 ? <em>{children}</em> : children}
                </strong>
              )
          }
        }
      } else if (links) {
        let label = token.replace(/[.,!?;:]+$/, '')
        if (label.endsWith(')') && !label.includes('(')) label = label.replace(/\)+$/, '')
        const href = label.startsWith('www.')
          ? 'https://' + label
          : label.includes('@') && !label.includes('://')
            ? 'mailto:' + label
            : label
        node = (
          <a key={key} href={href}>
            {label}
          </a>
        )
        end = at + label.length
      }
      if (at > cursor) nodes.push(text.slice(cursor, at))
      nodes.push(node)
      cursor = end
      tokens.lastIndex = end
    }
    if (cursor < text.length) nodes.push(text.slice(cursor))
    return nodes
  }

  function blocks(input: string[], live: boolean, depth = 0): ReactNode[] {
    if (depth > 32) return [input.join('\n')]
    const output: ReactNode[] = []
    for (let at = 0; at < input.length; ) {
      const line = input[at]
      const key = at++
      if (!line.trim()) continue
      const code = fence.exec(line)
      const title = heading.exec(line)
      const marker = list.exec(line)
      if (code || /^(?: {4}|\t)/.test(line)) {
        const text: string[] = []
        let closedFence = !code
        if (code) {
          for (; at < input.length; at++) {
            const close = fence.exec(input[at])
            if (close && closesMarkdownFence(close, code[1])) {
              closedFence = true
              at++
              break
            }
            text.push(input[at])
          }
        } else {
          text.push(line.replace(/^(?: {4}|\t)/, ''))
          while (
            at < input.length &&
            (/^(?: {4}|\t)/.test(input[at]) || !input[at].trim())
          )
            text.push(input[at++].replace(/^(?: {4}|\t)/, ''))
          while (text.at(-1) === '') text.pop()
        }
        const language = code?.[2].trim().split(/\s+/)[0]
        const rawCode = text.join('\n')
        const liveCode = live && !closedFence && at === input.length
        output.push(
          <pre key={key}>
            <code className={language ? 'language-' + language : undefined}>
              {renderCode ? renderCode(rawCode, language, liveCode) : rawCode}
            </code>
          </pre>,
        )
      } else if (title || /^ {0,3}(?:=+|-+)\s*$/.test(input[at] ?? '')) {
        const level = title?.[1].length ?? (input[at++].trim()[0] === '=' ? 1 : 2)
        const headingStyles =
          level === 1
            ? 'h1'
            : level === 2
              ? 'h2'
              : level === 3
                ? 'h3'
                : level === 4
                  ? 'h4'
                  : level === 5
                    ? 'h5'
                    : 'h6'
        const liveHeading = live && at === input.length
        const content = renderInline(
          inline(title ? title[2].replace(/\s+#+\s*$/, '') : line.trim(), liveHeading),
          liveHeading,
        )
        output.push(
          createElement(
            headingStyles,
            { key, id: headingSlug(headingText(content)) },
            content,
          ),
        )
      } else if (rule.test(line)) {
        output.push(<hr key={key} />)
      } else if (quote.test(line)) {
        const body = [line.replace(quote, '')]
        while (at < input.length && quote.test(input[at]))
          body.push(input[at++].replace(quote, ''))
        output.push(
          <blockquote key={key}>
            {blocks(body, live && at === input.length, depth + 1)}
          </blockquote>,
        )
      } else if (marker) {
        const items: ReactNode[] = []
        const ordered = /^\d/.test(marker[2])
        const start = ordered ? Number.parseInt(marker[2], 10) : undefined
        let current: RegExpExecArray | null = marker
        do {
          const body = [current[4]]
          const indent =
            current[1].length + current[2].length + Math.max(1, current[3].length)
          while (
            at < input.length &&
            (input[at].startsWith(' '.repeat(indent)) ||
              (!input[at].trim() && input[at + 1]?.startsWith(' '.repeat(indent))))
          )
            body.push(input[at++].slice(indent))
          const task = /^\[([ xX])\][ \t]+/.exec(body[0])
          if (task) body[0] = body[0].slice(task[0].length)
          const liveItem = live && at === input.length
          items.push(
            <li key={items.length}>
              {task && <input type="checkbox" checked={task[1] !== ' '} disabled />}
              {blocks(body, liveItem, depth + 1)}
            </li>,
          )
          current = list.exec(input[at] ?? '')
          if (current && /^\d/.test(current[2]) === ordered && !rule.test(input[at])) at++
          else current = null
        } while (current)
        output.push(createElement(ordered ? 'ol' : 'ul', { key, start }, items))
      } else if (
        line.includes('|') &&
        tableDivider.test(input[at] ?? '') &&
        tableCells(line).length === tableCells(input[at]).length
      ) {
        const headers = tableCells(line)
        const alignment = tableCells(input[at++]).map((cell) =>
          cell.endsWith(':')
            ? cell.startsWith(':')
              ? 'center'
              : 'right'
            : cell.startsWith(':')
              ? 'left'
              : undefined,
        )
        const rows: string[][] = []
        while (input[at]?.trim() && input[at].includes('|'))
          rows.push(tableCells(input[at++]))
        const liveRow = live && at === input.length
        output.push(
          <div key={key} className="one-markdown-table">
            <table>
              <thead>
                <tr>
                  {headers.map((cell, column) => (
                    <th key={column} style={{ textAlign: alignment[column] }}>
                      {renderInline(inline(cell))}
                    </th>
                  ))}
                </tr>
              </thead>
              <tbody>
                {rows.map((row, index) => (
                  <tr key={index}>
                    {headers.map((_, column) => (
                      <td key={column} style={{ textAlign: alignment[column] }}>
                        {renderInline(
                          inline(row[column] ?? '', liveRow && index === rows.length - 1),
                          liveRow && index === rows.length - 1,
                        )}
                      </td>
                    ))}
                  </tr>
                ))}
              </tbody>
            </table>
          </div>,
        )
      } else {
        const paragraph = [line.trimStart()]
        while (
          input[at]?.trim() &&
          !heading.test(input[at]) &&
          !fence.test(input[at]) &&
          !quote.test(input[at]) &&
          !list.test(input[at]) &&
          !rule.test(input[at])
        )
          paragraph.push(input[at++].trimStart())
        // a paragraph stays open until a blank line closes it
        const livePara =
          live && (at === input.length || (at === input.length - 1 && !input[at]!.trim()))
        const text = paragraph.join('\n')
        // the next image's markup never streams in as text; a row of images appears whole once
        // its paragraph closes, so earlier images never resize as later ones arrive
        const pendingImage = livePara
          ? /(?:^|\n)[ \t]*!(?:\[[^\]\n]*(?:\](?:\([^)\s]*)?)?)?$/.exec(text)
          : null
        const nodes = inline(
          pendingImage ? text.slice(0, pendingImage.index) : text,
          livePara,
        )
        const visible = nodes.filter((node) => typeof node !== 'string' || node.trim())
        const imageRow = visible.every((item) => isImage(item) && !item.align)
        if (livePara && imageRow) continue
        if (visible.length && imageRow)
          output.push(
            <div key={key} className="one-markdown-images">
              {renderInline(visible)}
            </div>,
          )
        else if (visible.length)
          output.push(<p key={key}>{renderInline(nodes, livePara)}</p>)
      }
    }
    return output
  }

  return blocks(lines, streaming)
}

// every image in the source, in document order, including ones the mounted window has not reported
export function markdownDocumentImages(
  source: string,
  streaming = false,
): { url: string; title?: string }[] {
  if (!/!\[|<img\b/i.test(source)) return []
  const images: { url: string; title?: string }[] = []
  markdownMarkup(source, streaming, ({ url, alt, title }) => {
    images.push({ url, title: title ?? (alt || undefined) })
    return null
  })
  return images
}

function decodeMarkdownUrl(url: string) {
  if (!url.includes('%')) return url
  try {
    return decodeURI(url)
  } catch {
    return url
  }
}

export function markdownImageIndex(images: readonly { url: string }[], url: string) {
  const decoded = decodeMarkdownUrl(url)
  return images.findIndex(
    (image) =>
      image.url === url ||
      image.url === decoded ||
      decodeMarkdownUrl(image.url) === decoded,
  )
}
