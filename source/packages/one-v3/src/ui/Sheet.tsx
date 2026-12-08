import * as Dialog from './Dialog'
import type { ComponentProps } from 'react'

// Tamagui's Sheet and Base UI's Drawer: the dialog engine always presented as a
// bottom sheet, so each platform keeps one sheet. `modal={false}` is the
// accessory sheet that keeps the screen behind it live, as over a map.

export type SheetRootProps = Omit<ComponentProps<typeof Dialog.Root>, 'presentation'>

export function Root(props: SheetRootProps) {
  return <Dialog.Root {...props} presentation="sheet" />
}

export { Backdrop, Close, Description, Popup, Title, Trigger, Viewport } from './Dialog'
export type { SheetInset, SheetInsetSide, SheetInsetValue } from './Dialog'
