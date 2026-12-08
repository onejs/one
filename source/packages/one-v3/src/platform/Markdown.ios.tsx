import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'
import { NativeMarkdownControl, type MarkdownProps } from './MarkdownNative'

export { prefetchMarkdown } from './MarkdownNative'
export type { MarkdownProps } from './MarkdownNative'

function openLink(url: string) {
  void appleLinkingIOS.open(url).catch(console.error)
}

export function Markdown({ onLinkPress = openLink, ...props }: MarkdownProps) {
  return (
    <NativeMarkdownControl
      {...props}
      fontScalingRamp="oneBody"
      onLinkPress={onLinkPress}
    />
  )
}
