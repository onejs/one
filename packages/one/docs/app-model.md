---
title: "App model and One UI"
description: "Semantic HTML, one/ui controls, VirtualList, Code and Diff, Presence, dialogs, sheets, menus, and the UI.* vs One.* split."
---

A One app is React components written with semantic HTML (`main`, `section`, `header`, `nav`, `label`, `button`, `input`, `ul`, `li`) and ordinary CSS. On the web they render to the DOM. On native, a shared C++ engine lays out, styles, renders and handles input for the portable subset of HTML and CSS, and One's app TypeScript preset and `one check` keep shared code inside that subset.

One screens do not use React Native's primitives (`View`, `Text`, `Pressable`, `FlatList`, `StyleSheet`).

## `UI.*` vs `One.*` services

| Area | Purpose |
| --- | --- |
| `UI.*` (`import * as UI from 'one/ui'`) | Interactive controls, dialogs, sheets, menus, virtualized lists, exit transitions, 2D canvas drawing, and GPU shaders. |
| `One.*` | OS and device services (`One.Haptics`, `One.Purchases`, `One.Notifications`, `One.Passkeys`, `One.LocalAuthentication`, `One.ImagePicker`, `One.DocumentPicker`, `One.Storage`, `One.SecureStore`, `One.Clipboard`, `One.Share`, `One.Speech`, `One.LanguageModel`, `One.Updates`, `One.Crypto`). |
| Data | Not tied to a backend or auth provider: use route loaders and `+api.ts` endpoints with any database or service, `one/data` for SQLite schemas and migrations, or any sync engine. See [Data and sync](data.md). |

## `one/ui` control catalog

Import catalog controls from `one/ui` by name, or the whole catalog with `import * as UI from 'one/ui'`.

| Category | Exports on `one/ui` | Reference |
| --- | --- | --- |
| Actions and inputs | `Button`, `CommandButton`, `Input`, `TextArea`, `DateField`, `Checkbox`, `Radio`, `RadioGroup`, `Switch`, `Slider`, `Toggle`, `ToggleGroup`, `Field`, `Fieldset`, `Form`, `Group`, `Progress`, `Spinner` | [Form and action controls](ui-controls.md) |
| Navigation and lists | `Tabs`, `Accordion`, `Collapsible`, `Toolbar`, `Menubar`, `List`, `ListItem`, `Scroll`, `VirtualList`, `Swipeable` | [VirtualList & scrolling](ui-virtual-list.md), [Tabs & disclosure](ui-disclosure.md) |
| Dialogs | `Dialog`, `AlertDialog` | [Dialog](ui-dialog.md) |
| Sheets | `Sheet` | [Sheet](ui-sheet.md) |
| Menus | `Menu`, `ContextMenu`, `Select` | [Menu](ui-menu.md) |
| Popover, Tooltip, and Toast | `Popover`, `Tooltip`, `Toast` | [Popover, Tooltip, and Toast](ui-popover.md) |
| Content, motion, graphics | `Code`, `Diff`, `Presence`, `Canvas`, `Drawing`, `Shader`, `ShaderEffect`, `MediaViewer`, `Glass` | [Code and Diff](ui-code.md), [Shaders, Canvas, and 3D](graphics.md); `Markdown` comes from [`one/markdown`](markdown.md) |

```tsx fileName=components/Details.tsx
import * as UI from 'one/ui'
import { useState } from 'react'

export function Details() {
  const [open, setOpen] = useState(false)

  return (
    <section>
      <UI.Button aria-expanded={open} onClick={() => setOpen(!open)}>
        Details
      </UI.Button>
      {open && <p>Notifications are off.</p>}
    </section>
  )
}
```

Compound controls come in parts (`Root`, `Trigger`, `Popup`, `Title`, `Description`, `Close`) that handle keyboard navigation, focus and dismissal. Give every interactive control a visible label or an accessible name.

## Dialogs, sheets, and menus

`Dialog`, `AlertDialog`, `Sheet`, `Menu`, `ContextMenu`, `Select`, `Popover`, `Tooltip`, and `Toast` from `one/ui` present natively on iOS, macOS and Android, and as accessible DOM on the web.

| Component | Behavior |
| --- | --- |
| `Dialog.Root` | Takes `presentation`: `"card"`, `"sheet"`, or `"adaptive"` (a card at 600px and wider and a bottom sheet below). On iOS the card is a UIKit form sheet and the sheet fits its content. |
| `Sheet.Root` | Always presents a bottom sheet. Pass `modal={false}` to leave the screen behind it usable. |
| `Popover.Root` | Takes controlled `open` and `onOpenChange`, and an `anchor`: an element, or any object with `getBoundingClientRect()`. |

Dialog and sheet roots are controlled: pass `open` and `onOpenChange`.

```tsx fileName=components/ConfirmSheet.tsx
import { Dialog } from 'one/ui'
import { useState } from 'react'

export function ConfirmSheet() {
  const [open, setOpen] = useState(false)

  return (
    <Dialog.Root open={open} onOpenChange={setOpen} presentation="adaptive">
      <Dialog.Trigger>Archive item</Dialog.Trigger>
      <Dialog.Viewport>
        <Dialog.Backdrop />
        <Dialog.Popup>
          <Dialog.Title>Archive item?</Dialog.Title>
          <Dialog.Description>
            You can restore it later from settings.
          </Dialog.Description>
          <Dialog.Close>Done</Dialog.Close>
        </Dialog.Popup>
      </Dialog.Viewport>
    </Dialog.Root>
  )
}
```

## Virtualized lists

Use `UI.VirtualList` for long lists and feeds; it renders only the rows near the viewport. Pass `items`, `itemKey`, `renderItem` and `estimatedRowHeight`. Optional props include `overscan`, `followEnd` (for chat timelines), `initialIndex`, `pinnedIndices`, `header`, `footer`, `empty`, `onStartReached`, `onEndReached`, `prefetchItem`, `refresh`, and a `ref` typed `VirtualListHandle` (imported from `one`) with `scrollTo`, `scrollToEnd` and `scrollToIndex`. The full prop table is in [VirtualList and scrolling](ui-virtual-list.md).

On iOS, a list with `onSelectItem` inside a navigation stack keeps the tapped row selected as the detail opens. UIKit clears that selection in step with the return transition and restores it if the back swipe is cancelled.

Set `navigationSelectionKey` to an `itemKey` when opening the detail from elsewhere. Once the detail fully covers the list, UIKit selects the row and centers it without animation if any part is outside the viewport. A fully visible row keeps its current scroll position. Programmatic selection does not call `onSelectItem`. Clear the prop between visits to the same row. This prop applies to iOS lists with `onSelectItem` and without a controlled `selectedKey`.

Set `motion={true}` to animate visible changes with One’s default spring. History prepends preserve the reader’s position. Use [per-change motion and item anchors](ui-virtual-list.md#customize-a-list-transition) when a feed needs a different driver or a disclosure must stay in view.

```tsx fileName=components/MessageList.tsx
import * as UI from 'one/ui'

type Message = { id: string; text: string }

export function MessageList({ messages }: { messages: readonly Message[] }) {
  return (
    <UI.VirtualList
      items={messages}
      itemKey={(item) => item.id}
      estimatedRowHeight={56}
      followEnd
      style={{ flex: 1 }}
      renderItem={(item) => <article style={{ padding: 12 }}>{item.text}</article>}
    />
  )
}
```

## Exit transitions

Wrap conditionally rendered, keyed children in `UI.Presence`. When a child leaves, `Presence` keeps it in place with `hidden` set until its CSS exit transition or animation finishes, then unmounts it. If the same key comes back first, `hidden` is removed and the transition reverses.

```tsx fileName=components/BannerPresence.tsx
import * as UI from 'one/ui'

export function BannerPresence({ visible }: { visible: boolean }) {
  return (
    <UI.Presence>
      {visible && (
        <aside key="banner" style={{ padding: 12 }}>
          Saved to device.
        </aside>
      )}
    </UI.Presence>
  )
}
```

## Platform files

Import without an extension (`./Editor`) and add platform variants beside the shared `Editor.tsx`: `Editor.web.tsx`, `Editor.native.tsx` (every native target), `Editor.ios.tsx`, `Editor.android.tsx`, `Editor.desktop.tsx` (macOS, Linux and Windows), `Editor.macos.tsx` or `Editor.linux.tsx`. The most specific file wins. Give every variant the same props. For a small difference, branch on `process.env.ONE_PLATFORM`, which is fixed at build time. On phones, pad top-level headers and footers with `env(safe-area-inset-top)` and `env(safe-area-inset-bottom)`, or use `UI.SafeArea.View`, so content clears the status bar and home indicator. See [Native capabilities](native.md) for OS APIs and build targets.
