---
title: "Dialog"
description: "Modal and adaptive dialogs and alert dialogs on iOS, Android, macOS, Linux, and the web."
---

Import `{ Dialog, AlertDialog }` from `one/ui`. Dialogs share one set of parts (`Root`, `Trigger`, `Viewport`, `Backdrop`, `Popup`, `Title`, `Description`, `Close`) and use each platform's own presentation: the native `<dialog>` top layer on the web, a UIKit sheet or system alert on iOS, and Material 3 dialogs on Android.

<DocExample name="dialog" />

## Controls

| Control | Parts | Behavior |
| --- | --- | --- |
| `Dialog` | `Root`, `Trigger`, `Viewport`, `Backdrop`, `Popup`, `Title`, `Description`, `Close` | A centered card by default; `presentation` picks a bottom sheet, a full-screen cover, or whichever fits the viewport width. |
| `AlertDialog` | `Root`, `Trigger`, `Viewport`, `Backdrop`, `Popup`, `Title`, `Description`, `Close` | A confirmation dialog. As a card, pressing outside does not close it; Escape and `Close` do. As a sheet it acts as an action sheet, which an outside press dismisses. Uses the system alert or action sheet on iOS. |

## Usage

`Dialog.Root` is controlled: pass `open` and `onOpenChange`. Its `presentation` is `"card"` (the default), `"sheet"`, `"cover"`, or `"adaptive"`. `"adaptive"` opens a centered card 600 px wide and up and a bottom sheet below that; on iOS the card is a UIKit form sheet and the sheet fits its content. `"cover"` fills the screen: a full-screen cover on iOS, a full-screen dialog on Android, and a panel filling the viewport on the web.

```tsx fileName=components/ArchiveDialog.tsx
import { Dialog } from 'one/ui'
import { useState } from 'react'

export function ArchiveDialog() {
  const [open, setOpen] = useState(false)

  return (
    <Dialog.Root open={open} onOpenChange={setOpen} presentation="adaptive">
      <Dialog.Trigger>Archive project</Dialog.Trigger>
      <Dialog.Viewport>
        <Dialog.Backdrop />
        <Dialog.Popup>
          <Dialog.Title>Archive project?</Dialog.Title>
          <Dialog.Description>
            Members keep read access and you can restore it from settings.
          </Dialog.Description>
          <Dialog.Close>Done</Dialog.Close>
        </Dialog.Popup>
      </Dialog.Viewport>
    </Dialog.Root>
  )
}
```

Inside a dialog, `UI.Dialog.useDialogPresentation()` returns the presentation in use, and `UI.Dialog.useDialogScrollIntoView()` returns a function that scrolls a bottom sheet's content back to its top so a swapped pane shows its header.

## Related

- [Sheet](ui-sheet.md)
- [Menu](ui-menu.md)
- [Popover, Tooltip, and Toast](ui-popover.md)
- [Form controls](ui-controls.md)
- [Presentations](components-Presentations.md)
