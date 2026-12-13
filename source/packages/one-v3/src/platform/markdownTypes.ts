import type { JSXEnvelope } from '../router/loaderJSXTypes'
import type { ReactNode } from 'react'

// a synchronous result renders in the same commit as the text that closed the block
export type MarkdownBlockRenderer = (
  source: string,
) => ReactNode | JSXEnvelope | Promise<JSXEnvelope>

export type MarkdownProps = {
  source: string
  // added to the root `div.one-markdown`; style the document with ordinary CSS under it
  className?: string
  // padding around the content, as CSS padding; a wide table scrolls the full
  // width, with the side inset as its padding at either end
  inset?: number | { top?: number; right?: number; bottom?: number; left?: number }
  // Literal rendered text. activeIndex is zero-based across the document.
  search?: { query: string; activeIndex?: number }
  streaming?: boolean
  allowFontScaling?: boolean
  // text (the default) selects with native handles and Copy; none turns selection and Copy off
  userSelect?: 'text' | 'none'
  onLinkPress?(url: string): void
  renderBlock?: MarkdownBlockRenderer
}
