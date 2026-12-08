import type { MarkdownOptions } from '../platform/markdownBlockCore'

export {
  readMarkdownFrontmatter,
  renderMarkdown,
  renderMarkdownBlock,
  type MarkdownComponents,
  type MarkdownHeading,
  type MarkdownOptions,
} from './markdownCore'

export async function renderMarkdownFile(
  _path: string,
  _options: MarkdownOptions = {},
): Promise<never> {
  throw new Error('[one] renderMarkdownFile requires a server runtime')
}
