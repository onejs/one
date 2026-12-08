import type { MarkdownProps } from './markdownTypes'
import type { CSSProperties } from 'react'

// the root element every platform renders around a document: `div.one-markdown`,
// padded by the inset, which a wide table scrolls through
export function markdownRootProps({
  className,
  inset,
  userSelect,
}: Pick<MarkdownProps, 'className' | 'inset' | 'userSelect'>) {
  const sides =
    typeof inset === 'number'
      ? { top: inset, right: inset, bottom: inset, left: inset }
      : inset
  const style: CSSProperties & { [variable: `--${string}`]: string } = {}
  if (sides) {
    const { top = 0, right = 0, bottom = 0, left = 0 } = sides
    style.padding = `${top}px ${right}px ${bottom}px ${left}px`
    style['--one-markdown-inset-left'] = `${left}px`
    style['--one-markdown-inset-right'] = `${right}px`
  }
  if (userSelect === 'none') {
    style.userSelect = 'none'
    style.WebkitUserSelect = 'none'
  }
  return {
    className: className ? `one-markdown ${className}` : 'one-markdown',
    'data-inset': sides ? '' : undefined,
    style,
  }
}
