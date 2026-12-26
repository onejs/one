import { openLink } from './linking.desktop'
import { NativeMarkdownControl, type MarkdownProps } from './MarkdownNative'

export { prefetchMarkdown } from './MarkdownNative'
export type { MarkdownProps } from './MarkdownNative'

export function Markdown({ onLinkPress = openLink, ...props }: MarkdownProps) {
  return <NativeMarkdownControl {...props} onLinkPress={onLinkPress} />
}
