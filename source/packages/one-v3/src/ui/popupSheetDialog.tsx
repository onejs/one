import * as Dialog from './Dialog'
import type { ReactNode } from 'react'

// a popup presented as a bottom sheet: Dialog's sheet parts around the popup's
// own element, which keeps its role. a press on the dim, a swipe down or Escape
// closes it through the popup's engine, so its open change can still be canceled

export type SheetDismissReason = 'outside-press' | 'escape-key'

export function PopupSheetDialog({
  open,
  close,
  settled,
  children,
}: {
  open: boolean
  close: (reason: SheetDismissReason, event: Event | undefined) => boolean
  settled: (open: boolean) => void
  children: ReactNode
}) {
  return (
    <Dialog.Root
      open={open}
      presentation="sheet"
      initialFocus="popup"
      onOpenChange={(open, details) => {
        if (open) return
        if (
          !close(
            details.reason === 'escape-key' ? 'escape-key' : 'outside-press',
            details.event,
          )
        )
          details.cancel()
      }}
      onOpenChangeComplete={settled}
    >
      <Dialog.Viewport>
        <Dialog.Backdrop />
        <Dialog.Popup>{children}</Dialog.Popup>
      </Dialog.Viewport>
    </Dialog.Root>
  )
}
