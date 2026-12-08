import { readFile } from 'node:fs/promises'
import { watchFile } from '@one/bundler/request-context'
import { renderMarkdown, type MarkdownOptions } from './markdownCore'

export {
  readMarkdownFrontmatter,
  renderMarkdown,
  renderMarkdownBlock,
  type MarkdownComponents,
  type MarkdownHeading,
  type MarkdownOptions,
} from './markdownCore'

export async function renderMarkdownFile(path: string, options: MarkdownOptions = {}) {
  watchFile(path)
  return renderMarkdown(await readFile(path, 'utf8'), options)
}
