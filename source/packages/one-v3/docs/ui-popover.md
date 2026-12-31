---
title: "Popover, Tooltip, and Toast"
description: "Anchored popovers, hover and focus tooltips, and swipeable toast notifications."
---

Import `{ Popover, Tooltip, Toast }` from `one/ui`. On the web they render in the native top layer; on macOS popovers and tooltips use the system controls; on iOS and Android tooltips populate system tooltips and screen-reader hints.

<DocExample name="popover" />

## Controls

| Control | Parts | Behavior |
| --- | --- | --- |
| `Popover` | `Root`, `Trigger`, `Viewport`, `Popup`, `Arrow`, `Title`, `Description`, `Close` | Anchored to its trigger, an element, or any object with `getBoundingClientRect()`. |
| `Tooltip` | `Provider`, `Root`, `Trigger`, `Viewport`, `Popup`, `Arrow` | Shows on hover or focus. On iOS, Android, and macOS the popup's text becomes the system tooltip and screen-reader hint. |
| `Toast` | `Provider`, `Viewport`, `List`, `Root`, `Content`, `Title`, `Description`, `Action`, `Close`, `createToastManager`, `useToastManager` | A swipeable stack of toasts driven by `useToastManager()`. |

## Popover placement

`Popover.Root` takes `open` and `onOpenChange` to control it, and an `anchor` to place it against something other than its trigger: an element or any object with `getBoundingClientRect()`. `side` and `align` on `Popup` set placement, and `presentation` accepts `'popup'`, `'sheet'`, or `'adaptive'` on the web.

On the web a popup that doesn't fit on its `side` flips to the opposite side and stays `collisionPadding` (5 px by default) inside the viewport. Set `flip={false}` on `Popover.Popup` to keep the requested side regardless.

A `Popover.Trigger` drawn as a link with `render={<Link href="/docs" />}` follows the link when pressed. Add `openOnHover` to open its popup on hover.

## Skip a part's own handler

Your handler on any `one/ui` part runs before the part's own. Call `event.preventOneHandler()` in it to skip what the part does for that event. This tooltip opens on hover only when its label is cut off:

```tsx fileName=components/FileName.tsx
import * as UI from 'one/ui'

export function FileName({ name, isCut }: { name: string; isCut: boolean }) {
  return (
    <UI.Tooltip.Root>
      <UI.Tooltip.Trigger
        onPointerMove={(event) => {
          if (!isCut) event.preventOneHandler()
        }}
      >
        {name}
      </UI.Tooltip.Trigger>
      <UI.Tooltip.Popup>{name}</UI.Tooltip.Popup>
    </UI.Tooltip.Root>
  )
}
```

## Toast notifications

Wrap the app or a layout in `UI.Toast.Provider`, render the stack in `UI.Toast.Viewport`, and call `UI.Toast.useToastManager()` from any component inside to add or update a toast:

```tsx fileName=components/SaveWithToast.tsx
import * as UI from 'one/ui'

export function SaveWithToast() {
  const toast = UI.Toast.useToastManager()

  return (
    <UI.Button
      onClick={() => {
        toast.add({
          title: 'Saved',
          description: 'Changes synced to the server.',
        })
      }}
    >
      Save
    </UI.Button>
  )
}
```

## Related

- [Dialog](ui-dialog.md)
- [Sheet](ui-sheet.md)
- [Menu](ui-menu.md)
- [Form controls](ui-controls.md)
