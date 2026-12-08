import { androidLinking } from '@one/runtime/android/navigation'
import { NativeMarkdownControl, type MarkdownProps } from './MarkdownNative'

export { prefetchMarkdown } from './MarkdownNative'
export type { MarkdownProps } from './MarkdownNative'

function openLink(url: string) {
  void androidLinking.open(url).catch(console.error)
}

export function Markdown({ onLinkPress = openLink, ...props }: MarkdownProps) {
  return <NativeMarkdownControl {...props} onLinkPress={onLinkPress} />
}
