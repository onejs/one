import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'

export const Linking: {
  initialURL(): Promise<string | null>
  open(href: string): Promise<void>
  subscribe(receive: (url: string) => void): () => void
} = appleLinkingIOS

export const openSettings: () => Promise<void> = appleLinkingIOS.openSettings
