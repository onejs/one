---
title: "Menu"
description: "Native dropdown menus, context menus, and select pickers across iOS, macOS, Android, Linux, and the web."
---

Import `{ Menu, ContextMenu, Select }` from `one/ui`. Menus map to `UIMenu` on iOS, `NSMenu` on macOS, `PopupMenu` on Android, and keyboard-navigable menus on the web. `Select` maps to SwiftUI's menu `Picker` on iOS and an accessible listbox with typeahead on the web.

<DocExample name="menus" />

## Controls

| Control | Parts | Behavior |
| --- | --- | --- |
| `Menu` / `ContextMenu` | `Root`, `Trigger`, `Popup`, `Arrow`, `Item`, `ItemIcon`, `ItemSubtitle`, `CheckboxItem`, `CheckboxItemIndicator`, `RadioGroup`, `RadioItem`, `RadioItemIndicator`, `SubmenuRoot`, `SubmenuTrigger`, `Group`, `GroupLabel`, `Separator` | `UIMenu` on iOS, `PopupMenu` on Android, and a keyboard-navigable menu on the web. `ContextMenu` opens on right-click or long press. |
| `Select` | `Root`, `Label`, `Trigger`, `Value`, `Icon`, `Popup`, `List`, `ScrollUpArrow`, `ScrollDownArrow`, `Item`, `ItemText`, `ItemIndicator`, `Group`, `GroupLabel`, `Separator` | Picks one option with typeahead on the web and SwiftUI's menu `Picker` on iOS. |

## Dropdown and context menus

On web, `Menu.Root` and `ContextMenu.Root` accept controlled `open` and `onOpenChange`, plus `defaultOpen` to mount open. A press or dismiss the app doesn't accept never shows or hides the menu.

```tsx fileName=components/ActionMenu.tsx
import * as UI from 'one/ui'

export function ActionMenu({ onRename, onDelete }: { onRename: () => void; onDelete: () => void }) {
  return (
    <UI.Menu.Root>
      <UI.Menu.Trigger>Actions</UI.Menu.Trigger>
      <UI.Menu.Popup side="bottom" align="end">
        <UI.Menu.Item onClick={onRename}>Rename</UI.Menu.Item>
        <UI.Menu.Separator />
        <UI.Menu.Item onClick={onDelete}>Delete</UI.Menu.Item>
      </UI.Menu.Popup>
    </UI.Menu.Root>
  )
}
```

For a menu on right-click or long press, use `UI.ContextMenu`: it has every `Menu` part, and its `Trigger` wraps the area that opens it without adding a layout box. The menu opens at the press. On iOS the menu lifts the trigger, and its text can be selected with another hold while the menu is open; set `userSelect: 'none'` on text that shouldn't be.

## Subtitles, groups, and commands

A `Menu.ItemSubtitle` gives an item or `Menu.GroupLabel` a second line. Under a group label it names who or what the group is about. The web draws it under the label, iOS makes it the group's `UIMenu` subtitle, and Android shows the label alone.

```tsx
<UI.Menu.Group>
  <UI.Menu.GroupLabel>
    Ada<UI.Menu.ItemSubtitle>ada@example.com</UI.Menu.ItemSubtitle>
  </UI.Menu.GroupLabel>
  <UI.Menu.Item command="chat.toggle" />
</UI.Menu.Group>
```

A `Menu.Item` with a `command` takes the command's label, runs it, and shows its shortcut. On the web the shortcut renders in the `menu.item-shortcut` part (`⌘\` on Apple keyboards, `Ctrl+\` elsewhere). iOS and Android register the command's key with the system so hardware keys work and the shortcut appears in the system shortcut list.

## Select and adaptive presentation

`presentation` on `Select.Root`, `Menu.Root`, and `ContextMenu.Root` controls web layout: `'popup'` (default) anchors the popup to its trigger, `'sheet'` presents it in a bottom sheet you can drag or press outside to dismiss, and `'adaptive'` uses a sheet below 600 px wide and a popup above that. In a sheet menu, a submenu opens as a page in the same sheet with a back row at the top. iOS and Android present these controls natively, so the prop only affects the web.

```tsx
<UI.Select.Root presentation="adaptive" items={items} value={value} onValueChange={setValue}>
  <UI.Select.Trigger />
  <UI.Select.Popup>{/* options */}</UI.Select.Popup>
</UI.Select.Root>
```

On web, a popup that doesn't fit on its `side` flips to the opposite side and stays `collisionPadding` (5 px by default) inside the viewport. `Menu.Arrow` points from the popup at its trigger, submenu row, or context press point and follows the trigger when shifted; native menus draw no arrow.

## Related

- [Dialog](ui-dialog.md)
- [Sheet](ui-sheet.md)
- [Popover, Tooltip, and Toast](ui-popover.md)
- [Toolbar and Menus](native/toolbar.md)
- [iOS Presentations and Menus](native/ios-presentations.md)
