---
title: iOS Navigation and Toolbar
description: SwiftUI NavigationStack, NavigationSplitView, and Toolbar entries under one/ios
---

<NativeHero
  src="/native/ios-navigation.webp"
  alt="one/ios NavigationStack with an inline title and toolbar buttons drawn by SwiftUI"
/>

`one/ios` navigation chrome is SwiftUI's own: a real `NavigationStack`
whose root is its non-toolbar children, with the navigation bar filled by
`Toolbar` entries, and a two or three column `NavigationSplitView` for
sidebar layouts. Title, display mode, and the other scalar navigation
modifiers are set through `swiftStyle`; the bar has no props of its own.

This is the SwiftUI toolbar that fills the navigation bar, distinct from the
UIKit bottom toolbar (`Stack.Toolbar placement="bottom"`)
covered in [Toolbar and Menus](toolbar.md).

## Usage

```tsx
import { iOS } from 'one/ios'

function Mailbox({ save }: { save: () => void }) {
  return (
    <iOS.NavigationStack
      style={{ flex: 1 }}
      swiftStyle={{ navigationTitleWithText: 'Mailbox', navigationBarTitleDisplayMode: 'inline' }}
    >
      <iOS.Toolbar>
        <iOS.ToolbarItem placement="primaryAction">
          <iOS.Button label="Save" onPress={save} />
        </iOS.ToolbarItem>
      </iOS.Toolbar>
      <span>Your messages.</span>
    </iOS.NavigationStack>
  )
}
```

The toolbar fills the navigation bar while the text is the stack's root
content. Set the title with `swiftStyle`, for example
`navigationTitleWithText: 'Mailbox'` with
`navigationBarTitleDisplayMode: 'inline'`.

## How it works

The stack hosts a SwiftUI `NavigationStack`. At render, children split
into two groups: `Toolbar` elements, which become ordered toolbar entries,
and everything else, which becomes the root content in the box SwiftUI
proposes. The stack merges every toolbar it is given. A split view instead
takes column markers, each holding its own content and an optional
toolbar.

Toolbar entries are markers: `Toolbar`, `ToolbarItem`, `ToolbarItemGroup`,
`ToolbarSpacer`, and the column markers never render where they are written
and throw when placed anywhere but their parent. Placements use SwiftUI names
checked against the device's iOS version, so a placement newer than the
running iOS throws before any native prop carries it.

## NavigationStack

`NavigationStack` is a SwiftUI navigation stack whose root is its
non-toolbar children. Children are `Toolbar` elements or any other content;
`ToolbarItem`, `ToolbarItemGroup`, and `ToolbarSpacer` belong inside a
`Toolbar`, never directly in the stack.

```tsx
import { iOS } from 'one/ios'

function Inbox({ save }: { save: () => void }) {
  return (
    <iOS.NavigationStack style={{ flex: 1 }}>
      <iOS.Toolbar>
        <iOS.ToolbarItem placement="primaryAction">
          <iOS.Button label="Save" onPress={save} />
        </iOS.ToolbarItem>
      </iOS.Toolbar>
      <span>Your messages.</span>
    </iOS.NavigationStack>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#NavigationStackProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Toolbar elements and the root content."
    }
  ]}
/>

## Bar modifiers

The stack reads these `swiftStyle` modifiers inside the `NavigationStack`, so
each one changes the navigation bar of the stack it is set on.

```tsx
<iOS.NavigationStack
  style={{ flex: 1 }}
  swiftStyle={{
    navigationTitleWithText: 'Accounts',
    navigationBarTitleDisplayMode: 'inline',
    toolbarBackground: { visibility: 'visible', bars: 'navigationBar' },
    toolbarColorScheme: { colorScheme: 'dark', bars: 'navigationBar' },
    navigationBarBackButtonHidden: true,
  }}
>
  <p>Your accounts.</p>
</iOS.NavigationStack>
```

| Modifier | What it changes |
| --- | --- |
| `navigationTitleWithText`, `navigationBarTitleDisplayMode` | The bar title, shown large or inline. |
| `toolbarBackground`, `toolbarBackgroundVisibility` | Whether the bar draws its own background or lets content show through. |
| `toolbarColorScheme` | The light or dark scheme the bar is drawn in. |
| `toolbarVisibility` | Shows or hides the bar. |
| `navigationBarBackButtonHidden` | Hides the back button on a pushed screen. |
| `searchable` | Adds the search field and reports its text back. |

One's headless native host draws each of these on the navigation bar. A
`bars` value other than `automatic` or `navigationBar` belongs to a tab bar
or bottom toolbar, so headless runs throw instead of guessing, as they do
for any other navigation or toolbar modifier the host does not draw.

## NavigationSplitView

`NavigationSplitView` is SwiftUI's two or three column split view. Its direct
children are one `Sidebar`, an optional `Content`, and one `Detail`. Each
column accepts One content, one `Toolbar` whose entries sit inside
`Toolbar.Content`, and a column `swiftStyle` for its navigation title and
other column-level modifiers.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Mail({ mailboxes, addMailbox }: { mailboxes: { id: string; name: string }[]; addMailbox: () => void }) {
  const [selection, setSelection] = useState<string[]>([])

  return (
    <iOS.NavigationSplitView style={{ flex: 1 }}>
      <iOS.NavigationSplitView.Sidebar
        swiftStyle={{ navigationTitleWithText: 'Mailboxes' }}
      >
        <iOS.Toolbar>
          <iOS.List selection={selection} onSelectionChange={setSelection}>
            {mailboxes.map((mailbox) => (
              <iOS.Label
                key={mailbox.id}
                label={mailbox.name}
                systemImage="tray"
                swiftStyle={{ tag: mailbox.id }}
              />
            ))}
          </iOS.List>
          <iOS.Toolbar.Content>
            <iOS.ToolbarItem placement="topBarTrailing">
              <iOS.Button label="Add" onPress={addMailbox} />
            </iOS.ToolbarItem>
          </iOS.Toolbar.Content>
        </iOS.Toolbar>
      </iOS.NavigationSplitView.Sidebar>
      <iOS.NavigationSplitView.Detail>
        <span>Select a mailbox.</span>
      </iOS.NavigationSplitView.Detail>
    </iOS.NavigationSplitView>
  )
}
```

Omit `columnVisibility` and `preferredCompactColumn` to let SwiftUI manage
them. Supplying either prop makes it controlled: its callback reports the
native proposal, and the prop remains authoritative until React updates it.
`columnVisibility` is `automatic`, `all`, `doubleColumn`, or `detailOnly`;
`preferredCompactColumn` is `sidebar`, `content`, or `detail` and applies on
iOS 17 or later.

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#NavigationSplitViewProps"
  data={[
    {
      "name": "columnVisibility",
      "type": "NavigationSplitViewVisibility",
      "default": "\"automatic\"",
      "description": "The controlled visibility of the columns."
    },
    {
      "name": "onColumnVisibilityChange",
      "type": "(visibility: NavigationSplitViewVisibility) => void",
      "description": "Receives a native visibility proposal."
    },
    {
      "name": "preferredCompactColumn",
      "type": "NavigationSplitViewColumn",
      "default": "\"sidebar\"",
      "description": "The controlled compact column. Applies on iOS 17 or later."
    },
    {
      "name": "onPreferredCompactColumnChange",
      "type": "(column: NavigationSplitViewColumn) => void",
      "description": "Receives a native compact-column proposal."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "A Sidebar, optional Content, and Detail column."
    }
  ]}
/>

## Toolbar

`Toolbar` becomes one native toolbar. In a `NavigationStack` or `TabView`, its
children are `ToolbarItem`, `ToolbarItemGroup`, or `ToolbarSpacer` elements in
order. A split view column uses `Toolbar` as a content wrapper and puts those
entries inside `Toolbar.Content`. `NavigationStack` merges every toolbar it is
given, and `iOS.TabView` also takes a `Toolbar` child.

```tsx
import { iOS } from 'one/ios'

function SaveToolbar({ save }: { save: () => void }) {
  return (
    <iOS.Toolbar>
      <iOS.ToolbarItem placement="primaryAction">
        <iOS.Button label="Save" onPress={save} />
      </iOS.ToolbarItem>
    </iOS.Toolbar>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ToolbarProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Toolbar entries, or column content with a Toolbar.Content marker."
    }
  ]}
/>

## Toolbar.Content

`Toolbar.Content` marks the toolbar entries inside a split view column's
content wrapper. Its children follow the same order and types as a regular
toolbar: one `Toolbar.Content` per toolbar, and it needs children.

## ToolbarItem

`ToolbarItem` places one item in the bar. It needs children.

```tsx
import { iOS } from 'one/ios'

function EditItem({ edit }: { edit: () => void }) {
  return (
    <iOS.ToolbarItem placement="topBarTrailing">
      <iOS.Button label="Edit" onPress={edit} />
    </iOS.ToolbarItem>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ToolbarItemProps"
  data={[
    {
      "name": "placement",
      "type": "ToolbarItemPlacement",
      "default": "\"automatic\"",
      "description": "Where the item goes. See below."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The item, such as a iOS.Button."
    }
  ]}
/>

`ToolbarItemPlacement` is every SwiftUI placement: `automatic`, `principal`,
`navigation`, `primaryAction`, `secondaryAction`, `status`,
`confirmationAction`, `cancellationAction`, `destructiveAction`, `keyboard`,
`topBarLeading`, `topBarTrailing`, `topBarPinnedTrailing`,
`navigationBarLeading`, `navigationBarTrailing`, `title`, `largeTitle`,
`bottomBar`, `subtitle`, and `largeSubtitle`. A placement newer than the
running iOS throws.

## ToolbarItemGroup

`ToolbarItemGroup` places several items together. It needs children, and a
`systemImage` requires a `label`.

```tsx
import { iOS } from 'one/ios'

function PageControls({ back, forward }: { back: () => void; forward: () => void }) {
  return (
    <iOS.ToolbarItemGroup placement="bottomBar" label="Pages">
      <iOS.Button label="Back" onPress={back} />
      <iOS.Button label="Forward" onPress={forward} />
    </iOS.ToolbarItemGroup>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ToolbarItemGroupProps"
  data={[
    {
      "name": "placement",
      "type": "ToolbarItemPlacement",
      "default": "\"automatic\"",
      "description": "Where the group goes."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "Names the group when SwiftUI collapses it."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "An SF Symbol with the label. Needs a label."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The items."
    }
  ]}
/>

## DefaultToolbarItem

`DefaultToolbarItem` places one of the system's own toolbar items, such as
the search field, where you choose. It needs iOS 26 and takes no children.
With `kind="search"` and `placement="bottomBar"` on a `searchable` list,
plus `searchToolbarBehavior: 'minimize'` in the list's `swiftStyle`, the
field becomes the detached search button iPhone shows at the bottom of the
screen.

```tsx
import { iOS } from 'one/ios'

function BottomSearchToolbar() {
  return (
    <iOS.Toolbar>
      <iOS.DefaultToolbarItem kind="search" placement="bottomBar" />
      <iOS.ToolbarSpacer sizing="flexible" placement="bottomBar" />
    </iOS.Toolbar>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#DefaultToolbarItemProps"
  data={[
    {
      "name": "kind",
      "required": true,
      "type": "ToolbarDefaultItemKind",
      "description": "Which system item to place, such as search."
    },
    {
      "name": "placement",
      "type": "ToolbarItemPlacement",
      "description": "Where in the bars the item goes."
    }
  ]}
/>

## ToolbarSpacer

`ToolbarSpacer` spreads toolbar items apart. It needs iOS 26 and takes no
children.

```tsx
import { iOS } from 'one/ios'

function SpacedToolbar({ save }: { save: () => void }) {
  return (
    <iOS.Toolbar>
      <iOS.ToolbarItem placement="topBarLeading">
        <iOS.Button label="Save" onPress={save} />
      </iOS.ToolbarItem>
      <iOS.ToolbarSpacer sizing="flexible" />
    </iOS.Toolbar>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ToolbarSpacerProps"
  data={[
    {
      "name": "sizing",
      "type": "SpacerSizing",
      "default": "\"flexible\"",
      "description": "flexible fills the space; fixed adds a standard gap."
    },
    {
      "name": "placement",
      "type": "ToolbarItemPlacement",
      "default": "\"automatic\"",
      "description": "The bar the spacer sits in."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI chrome | Throws | Throws |
| Root | Native content | None | None |
| Columns | Split columns | None | None |

## Limits and gotchas

- **Entries belong in a toolbar.** A `ToolbarItem`, `ToolbarItemGroup`, or
  `ToolbarSpacer` directly in a `NavigationStack` or split view column throws,
  as does a `Toolbar.Content` outside its `Toolbar`.
- **Markers never render in place.** Rendering a `Toolbar`, entry, or column
  marker anywhere but its parent throws.
- **Split columns are strict.** The split view needs one `Sidebar` and one
  `Detail`, at most one `Content`, one `Toolbar` per column with at most one
  `Toolbar.Content`, and content in every column.
- **New placements throw on old iOS.** Each placement name is checked against
  the device version, and `ToolbarSpacer` needs iOS 26.
