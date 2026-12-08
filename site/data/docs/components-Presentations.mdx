---
title: "<Presentations />"
description: "Configure web sheet and modal wrappers for Stack.Screen presentations using UI.Sheet and Dialog."
---

`<Presentations />` sets the web components that draw `<Stack.Screen>` sheets and modals. Mount it once near your root `_layout.tsx`.

Without it, a presented screen renders inline on web. Use `Sheet` and `Dialog` from `one/ui` or supply your own presentation components.

## Usage

```tsx fileName=routes/_layout.tsx
import { Presentations, Slot } from 'one'
import { WebModal } from '~/components/WebModal'
import { WebSheet } from '~/components/WebSheet'

export default function Layout() {
  return (
    <Presentations web={{ sheet: WebSheet, modal: WebModal }}>
      <Slot />
    </Presentations>
  )
}
```

A `<Stack.Screen>` with a `presentation` option uses them on web, and the system sheet or modal on native:

```tsx
<Stack>
  <Stack.Screen
    name="compose"
    options={{ presentation: 'sheet', sheetAllowedDetents: [0.6, 1] }}
  />
</Stack>
```

## Writing a presentation wrapper

```tsx fileName=components/WebSheet.tsx
import { type SheetPresentationProps } from 'one'
import * as UI from 'one/ui'

export function WebSheet({ open, onOpenChange, children }: SheetPresentationProps) {
  return (
    <UI.Sheet.Root open={open} onOpenChange={onOpenChange}>
      <UI.Sheet.Viewport>
        <UI.Sheet.Backdrop />
        <UI.Sheet.Popup>{children}</UI.Sheet.Popup>
      </UI.Sheet.Viewport>
    </UI.Sheet.Root>
  )
}
```

| Prop | Type | Description |
| --- | --- | --- |
| `open` | `boolean` | `false` on the first render and `true` right after mount, so enter transitions can run. |
| `onOpenChange` | `(open: boolean) => void` | Call with `false` to dismiss the screen. |
| `options` | `SheetPresentationOptions` or `ModalPresentationOptions` | The screen's options. The type names `title` and `gestureEnabled`, plus `sheetAllowedDetents`, `sheetGrabberVisible`, `sheetCornerRadius` and `sheetExpandsWhenScrolledToEdge` for sheets. |
| `screen` | `ScreenEntry` | The screen: `key`, `name`, `params`, `href`, `options`, `element`. |
| `children` | `ReactNode` | The presented route's content. |

## Presentation mapping

- `sheet`: `'sheet'`, `'formSheet'`, `'pageSheet'`
- `modal`: any other presentation except `'card'` and `'push'` (`'modal'`, `'containedModal'`, `'fullScreenModal'`, `'transparentModal'`)

A nested `<Presentations />` overrides the components for its subtree. Native apps present system sheets and modals and ignore `web`.
