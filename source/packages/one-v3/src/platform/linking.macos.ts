import { appleLinking } from '@one/runtime/one/apple-app-services'
import type { NSWorkspace } from 'one/macos/AppKit'

export const Linking = Object.freeze({
  initialURL: () => appleLinking().initialURL(),
  subscribe: (receive: (url: string) => void) => appleLinking().subscribe(receive),
  async open(href: string) {
    const sdk: {
      NSWorkspace: typeof NSWorkspace
    } = require('one/macos/AppKit')
    if (!sdk.NSWorkspace.shared.open(href))
      throw new Error('Linking.open: macOS could not open the URL')
  },
})
