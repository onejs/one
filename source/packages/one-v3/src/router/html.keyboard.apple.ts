import { installDOMVirtualKeyboard } from '@one/runtime/web/dom-virtual-keyboard'
import type {} from '@one/runtime/native/hostCallContract'

export function installAppleVirtualKeyboard() {
  installDOMVirtualKeyboard({
    overlay: (overlays) =>
      __peachCall('virtualKeyboardOverlaysContent', Number(overlays)),
    show: () => __peachCall('keyboardFocus'),
    hide: () => __peachCall('keyboardDismiss'),
  })
}
