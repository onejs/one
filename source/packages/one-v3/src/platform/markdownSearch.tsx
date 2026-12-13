import { cloneElement, isValidElement, type ReactNode } from 'react'
import { markdownMarkup } from './markdownMarkup'
import type { MarkdownProps } from './markdownTypes'

type Search = NonNullable<MarkdownProps['search']>
type Match = { start: number; end: number; active: boolean }

// Keep the ordinal across text parts, but never search through an embedded component.
// Each MarkdownBlocks render owns its own cursor, including concurrent renders.
export function markdownSearch(
  { query, activeIndex }: Search,
  nativeLink?: MarkdownProps['onLinkPress'],
  image: Parameters<typeof markdownMarkup>[2] = ({ url, alt, title }, key) => (
    <img key={key} src={url} alt={alt} title={title} />
  ),
) {
  const needle = query.toWellFormed()
  let ordinal = 0
  return (source: string, streaming: boolean) => {
    const tree = markdownMarkup(source, streaming, image)
    const matches: Match[] = []
    let offset = 0
    let group = ''

    function flush() {
      if (!group) return
      if (needle) {
        let from = 0
        while (true) {
          const found = group.indexOf(needle, from)
          if (found < 0) break
          from = found + needle.length
          matches.push({
            start: offset + found,
            end: offset + from,
            active: ordinal++ === activeIndex,
          })
        }
      }
      offset += group.length
      group = ''
    }

    // Offsets count UTF-16 units in parser output, before CSS whitespace collapsing.
    // Only inline formatting joins neighboring leaves into a searchable string.
    function collect(node: ReactNode) {
      if (typeof node === 'string') group += node
      else if (Array.isArray(node)) node.forEach(collect)
      else if (isValidElement<{ children?: ReactNode }>(node)) {
        const inline =
          typeof node.type === 'string' &&
          /^(a|strong|em|del|s|code|span)$/.test(node.type)
        if (!inline) flush()
        collect(node.props.children)
        if (!inline) flush()
      }
    }
    collect(tree)
    flush()

    // Split only matching leaves. A match spanning multiple leaves keeps its
    // ordinal and each fragment stays under its original formatting and link.
    offset = 0
    let cursor = 0
    function decorate(node: ReactNode): ReactNode {
      if (Array.isArray(node)) return node.map(decorate)
      if (
        isValidElement<{
          children?: ReactNode
          href?: string
          onClick?: (event: { preventDefault(): void }) => void
        }>(node)
      ) {
        const { children, href } = node.props
        if (children == null) return node
        const onClick =
          node.type === 'a' && href && nativeLink ? () => nativeLink(href) : undefined
        return cloneElement(
          node,
          onClick
            ? {
                onClick(event) {
                  event.preventDefault()
                  onClick()
                },
              }
            : {},
          decorate(children),
        )
      }
      if (typeof node !== 'string') return node
      const base = offset
      offset += node.length
      if (!matches[cursor] || matches[cursor].start >= offset) return node
      const parts: ReactNode[] = []
      let from = 0
      while (cursor < matches.length && matches[cursor].start < offset) {
        const match = matches[cursor]
        const start = Math.max(0, match.start - base)
        if (start > from) parts.push(node.slice(from, start))
        from = Math.min(node.length, match.end - base)
        parts.push(
          <span
            key={start}
            className={match.active ? 'one-md-match one-md-active' : 'one-md-match'}
          >
            {node.slice(start, from)}
          </span>,
        )
        if (match.end > offset) break
        cursor++
      }
      if (from < node.length) parts.push(node.slice(from))
      return parts
    }
    return <div className="one-markdown-text">{decorate(tree)}</div>
  }
}
