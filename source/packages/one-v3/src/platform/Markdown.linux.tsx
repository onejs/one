import { NativeMarkdownControl, type MarkdownProps } from './MarkdownNative'

export { prefetchMarkdown } from './MarkdownNative'
export type { MarkdownProps } from './MarkdownNative'

function openLink(url: string) {
  void globalThis.peachOpenLinuxLink(url).catch(console.error)
}

export function Markdown({ onLinkPress = openLink, ...props }: MarkdownProps) {
  return <NativeMarkdownControl {...props} onLinkPress={onLinkPress} />
}
