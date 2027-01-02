---
title: Toolbar and Menus
description: Declarative Stack.Toolbar items drawn as native bar button items on iOS, and toolbar items on macOS, Android and Linux
---

`Stack.Toolbar` declares native toolbar items in the same compound style as
`Stack.Header`. One toolbar declares one `placement`: `left` and
`right` compile to native header items while `bottom`, the default, renders a
native `UIToolbar` at the bottom of the screen. This is the UIKit toolbar,
distinct from the SwiftUI toolbar in
[iOS Navigation and Toolbar](ios-navigation.md).

## Usage

```tsx
import { Stack } from 'one'

function IndexToolbar({ edit, share }: { edit: () => void; share: () => void }) {
  return (
    <Stack.Screen name="index">
      <Stack.Toolbar placement="left">
        <Stack.Toolbar.Button icon="pencil" onClick={edit}>
          Edit
        </Stack.Toolbar.Button>
      </Stack.Toolbar>
      <Stack.Toolbar placement="right">
        <Stack.Toolbar.Menu title="More" icon="ellipsis.circle">
          <Stack.Toolbar.MenuAction icon="square.and.arrow.up" onClick={share}>
            Share
          </Stack.Toolbar.MenuAction>
        </Stack.Toolbar.Menu>
      </Stack.Toolbar>
    </Stack.Screen>
  )
}
```

Each toolbar maps to header items on its side. Buttons take their label as text
children, an `icon` SF Symbol name, and `onClick`; menus nest `MenuAction`
children and `Menu` submenus.

## How it works

`Stack.Toolbar` children are descriptors, never rendered views: the converters
read them into native items. `left` maps to `unstable_headerLeftItems` and
`right` to `unstable_headerRightItems`, the stack's header-item options. They draw
in a visible header. On macOS header items become window toolbar items. `bottom` renders through a
toolbar host inside the screen's view controller, with each button or menu
becoming a `UIBarButtonItem` and menu actions becoming `UIMenu` and `UIAction`
elements.

On iPhone a tab bar covers a `bottom` toolbar, as it does in any UIKit app. Set
`hidesBottomBarWhenPushed` on a screen that has one.

Options are route-local and dynamic. A toolbar rendered in route content
applies through the screen's navigation options, so screen state can drive
items with no new API; `asChild` renders children as a custom header element
instead of header items. An explicit toolbar always wins over incoming options
on its own side: hidden items convert to nothing, so a toolbar whose items are
all hidden writes an empty array and clears inherited items, while an absent
toolbar preserves them.

## Header items

`left` and `right` toolbars live in layout config or route content and set
header items through navigation options. Children are `Button`, `Menu`, `Picker` and
`Spacer` descriptors; anything else is skipped. `Spacer`
needs a fixed `width` here; the flexible form is bottom only.

```tsx
import { Stack } from 'one'

function EditToolbar({ edit }: { edit: () => void }) {
  return (
    <Stack.Toolbar placement="left">
      <Stack.Toolbar.Button icon="pencil" onClick={edit}>
        Edit
      </Stack.Toolbar.Button>
      <Stack.Toolbar.Spacer width={12} />
    </Stack.Toolbar>
  )
}
```

Buttons take text children or a `Label` child, `icon` as an SF Symbol name or
image source, `tintColor` including dynamic iOS values, `variant`, `disabled`,
`hidden`, `selected`, and `onClick`. `separateBackground` opts out of the
shared background and `hidesSharedBackground` hides it behind the item for iOS
26 Liquid Glass. A `Badge` child adds a badge to the item. `identifier` names the item for tests.

## Bottom toolbar

`bottom` renders the navigation-controller toolbar in place and must mount in
screen content, where the responder chain reaches the screen view controller.
Anywhere else it renders nothing. Bottom items take the same props;
the bottom bar takes SF Symbol strings for icons. Hide the bar by unmounting
the toolbar or by setting `hidden` on its items.

```tsx
import { Stack } from 'one'

function ComposerToolbar({ add, hidden }: { add: () => void; hidden: boolean }) {
  return (
    <Stack.Toolbar>
      <Stack.Toolbar.Button icon="plus" hidden={hidden} onClick={add}>
        Add
      </Stack.Toolbar.Button>
      <Stack.Toolbar.Spacer />
      <Stack.Toolbar.SearchBarSlot />
    </Stack.Toolbar>
  )
}
```

`Spacer` without a width is flexible here, and `SearchBarSlot` embeds the
screen search bar. The bottom toolbar renders nothing off iOS.

## Platform differences

| | iOS | macOS | Android | Linux | Windows | Web |
| --- | --- | --- | --- | --- | --- | --- |
| Header items | `UIBarButtonItem` | Window toolbar items | Labeled buttons and menus as toolbar actions | Labeled buttons, pickers and GTK menus in a row above the screen | Labeled buttons and pickers in a row above the screen | Renders nothing; [draw them yourself](../guides-headless-web.md#header-items) |
| Bottom bar | `UIToolbar` | Renders nothing | Renders nothing | Renders nothing | Renders nothing | Renders nothing |

## Limits and gotchas

- **Bottom toolbars mount in screen content.** Outside a screen a bottom
  toolbar renders nothing.
- **An explicit toolbar clears its side.** Declared items replace inherited
  ones, so all hidden means an empty bar. An absent toolbar preserves them.
- **Spacers differ by side.** Left and right spacers need a fixed width; only
  the bottom bar takes flexible spacers and the search bar slot.

## Credit

The native toolbar, menu action, and font helpers are adapted from
[Expo Router](https://github.com/expo/expo).
