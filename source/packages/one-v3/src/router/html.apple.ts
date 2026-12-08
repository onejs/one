import { installDOMClipboard } from '@one/runtime/web/dom-clipboard'
import { installAppleVirtualKeyboard } from './html.keyboard.apple'

export { installAppleVirtualKeyboard }

export function installAppleHTML() {
  const pasteboard = () =>
    import('../platform/clipboard/backend.sdk').then(({ domPasteboard }) => domPasteboard)
  installDOMClipboard({
    readText: async () => (await pasteboard()).readText(),
    writeText: async (text) => (await pasteboard()).writeText(text),
    readItems: async () => (await pasteboard()).readItems(),
    writeItems: async (items) => (await pasteboard()).writeItems(items),
  })
  installAppleVirtualKeyboard()
}
