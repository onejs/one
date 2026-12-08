---
title: "Sheet"
description: "Native bottom sheets with detents, swipe-to-dismiss, and non-modal accessory sheets."
---

Import `{ Sheet }` from `one/ui`. `Sheet` is a `Dialog` that always presents as a bottom sheet, with drag-to-dismiss, detents (`snapPoints`), and optional non-modal mode (`modal={false}`). On iOS it uses a native UIKit sheet with detents; on Android it uses a Material 3 bottom sheet; on the web it uses the `<dialog>` top layer with scroll-snap drag physics.

<DocExample name="sheet" />

## Parts and props

| Prop | Behavior |
| --- | --- |
| `open`, `onOpenChange` | Controlled open state. |
| `snapPoints` | Detents as viewport height fractions up to `1` or pixel heights above `1`. Without detents, the sheet fits its content. |
| `defaultSnapPoint` | Initial detent from `snapPoints`. Defaults to the largest detent. |
| `inset` | Distance from screen edges (pixels, CSS length, or per-side object). |
| `modal` | Defaults to `true`. Set `modal={false}` for an accessory sheet that keeps the screen behind it interactive, such as over a map or canvas. |

## Usage

```tsx fileName=components/InspectorSheet.tsx
import * as UI from 'one/ui'
import { useState } from 'react'

export function InspectorSheet() {
  const [open, setOpen] = useState(false)

  return (
    <UI.Sheet.Root open={open} onOpenChange={setOpen} modal={false}>
      <UI.Sheet.Trigger>Inspect layer</UI.Sheet.Trigger>
      <UI.Sheet.Viewport>
        <UI.Sheet.Popup>
          <UI.Sheet.Title>Layer inspector</UI.Sheet.Title>
          <UI.Sheet.Close>Close</UI.Sheet.Close>
        </UI.Sheet.Popup>
      </UI.Sheet.Viewport>
    </UI.Sheet.Root>
  )
}
```

## Related

- [Dialog](ui-dialog.md)
- [Menu](ui-menu.md)
- [iOS Presentations and Menus](native/ios-presentations.md)
- [Presentations](components-Presentations.md)
