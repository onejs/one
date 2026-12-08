---
title: iOS Lists and Forms
description: SwiftUI Form, Section, List, ScrollView, lazy stacks, and grids under one/ios
---

<NativeHero
  src="/native/ios-lists.webp"
  alt="one/ios List in the inset grouped style with section headers and symbol rows"
/>

`one/ios` lists, forms, and scrolling containers are SwiftUI's own: `Form`,
`List`, `OutlineGroup`, `ScrollView`, `ScrollViewReader`, `LazyVStack`, `LazyHStack`,
`LazyVGrid`, `LazyHGrid`, `Grid`, and `GridRow`, each composing its
children into one SwiftUI tree. The list containers are greedy: they take
the box they are given instead of reporting an ideal height, so give each
its own box rather than nesting one inside a stack.

Use `Form` for grouped settings screens, `List` for row lists with
selection and swipe actions, and `ScrollView` with lazy stacks or grids for
long or two-dimensional content. Row modifiers, swipe actions, pull to refresh,
and search arrive through `swiftStyle`.

## Usage

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

function Settings() {
  const airplane = useNativeState(false)

  return (
    <iOS.Form>
      <iOS.Section title="General">
        <iOS.Toggle
          label="Airplane Mode"
          isOn={airplane}
          onIsOnChange={(value) => airplane.set(value)}
        />
      </iOS.Section>
    </iOS.Form>
  )
}
```

The form fills its box and groups its rows into a titled section. The toggle
binds to a `NativeState` handle, so flips converge without a React render.

## How it works

List-family containers fill their parent's remaining space unless `style` gives
them sizing of their own. They compose their children into the parent's
SwiftUI tree, and when a row's props change the container republishes just
that row, keeping its identity and state. The `listStyle` name is
checked against the device's iOS version and unknown names throw.

Selection is tag based. Give each selectable row a unique string `tag` through
its `swiftStyle`; SwiftUI reports the selected tags and One parses the proposal
back in JavaScript. Omit `selection` and SwiftUI manages selection itself. When
supplied, it is controlled: `onSelectionChange` reports the native proposal and
the list moves only when the prop updates.

Search and pull to refresh are `swiftStyle` modifiers. Put `searchable` on a
`NavigationStack` around the list so iOS presents its native search field, keep
the text in React state, and filter the rows yourself. `refreshable` takes an
async callback that the bridge awaits before the indicator finishes.

## Form

`Form` is a grouped settings form. `sizing` `'fill'` flexes to its box;
`'content'` wraps its rows. Switching sizing remounts the form, so a fill
form never inherits a height the layout pinned for content sizing, or the
reverse. `Form` also takes
the environment props from [iOS Stacks](ios-stacks.md#environment).

```tsx
import { iOS } from 'one/ios'

function Profile() {
  return (
    <iOS.Form sizing="content">
      <iOS.Section title="Profile" footer="Shown on your public page.">
        <iOS.Text text="Ada Lovelace" />
      </iOS.Section>
    </iOS.Form>
  )
}
```

A content-sized form wraps its rows, so it fits naturally above other content
instead of filling the screen.

Its `swiftStyle` takes SwiftUI's scroll and form modifiers. Inside a sheet,
`scrollContentBackground: 'hidden'` drops the grouped panel so the sheet's own
glass shows through, as Apple's apps do:

```tsx
<iOS.Form swiftStyle={{ scrollContentBackground: 'hidden' }}>
  <iOS.Section title="Room">
    <iOS.Text text="Kitchen" />
  </iOS.Section>
</iOS.Form>
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#FormProps"
  data={[
    {
      "name": "sizing",
      "type": "FormSizing",
      "default": "\"fill\"",
      "description": "fill flexes to its box; content wraps its rows."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "Form modifiers such as scrollContentBackground."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Sections and rows."
    }
  ]}
/>

## Section

`Section` groups rows under a `title` header with a `footer` string beneath
them. Its `swiftStyle` takes SwiftUI section modifiers such as
`headerProminence` and `listSectionMargins`; React updates to them refresh that
section.

```tsx
import { iOS } from 'one/ios'

function Mailbox() {
  return (
    <iOS.List listStyle="insetGrouped" style={{ height: 320 }}>
      <iOS.Section
        title="Mailboxes"
        swiftStyle={{ headerProminence: 'increased' }}
      >
        <iOS.Label label="Inbox" systemImage="tray" />
      </iOS.Section>
    </iOS.List>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#SectionProps"
  data={[
    {
      "name": "title",
      "type": "string",
      "default": "\"\"",
      "description": "The header."
    },
    {
      "name": "footer",
      "type": "string",
      "default": "\"\"",
      "description": "Text under the rows."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "Section modifiers such as headerProminence."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The rows."
    }
  ]}
/>

## List

`List` is a SwiftUI list. `listStyle` is `'automatic'`, `'sidebar'`,
`'inset'`, `'grouped'`, `'insetGrouped'`, or `'plain'`.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Mailboxes({ mailboxes }: { mailboxes: { id: string; name: string }[] }) {
  const [selected, setSelected] = useState<string[]>([])

  return (
    <iOS.List selection={selected} onSelectionChange={setSelected}>
      {mailboxes.map((mailbox) => (
        <iOS.Label
          key={mailbox.id}
          label={mailbox.name}
          systemImage="tray"
          swiftStyle={{ tag: mailbox.id }}
        />
      ))}
    </iOS.List>
  )
}
```

Each row's `tag` identifies it in the selection array. The state update accepts
the native proposal, moving the list to match.

<PropsTable
  title="Props"
  source="listTypes.ts#ListProps"
  data={[
    {
      "name": "listStyle",
      "type": "ListStyle",
      "default": "\"automatic\"",
      "description": "automatic, sidebar, inset, grouped, insetGrouped, or plain."
    },
    {
      "name": "selection",
      "type": "string[]",
      "description": "Selected row tags. Supplying it makes selection controlled."
    },
    {
      "name": "onSelectionChange",
      "type": "(selection: string[]) => void",
      "description": "Receives the native selection proposal."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "List modifiers, scrollContentBackground, refreshable, and section spacing."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Sections and rows."
    }
  ]}
/>

### Search and refresh

Put `searchable` on the `NavigationStack` around the list and `refreshable` on
the list itself:

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function SearchableList({ items, reload }: { items: string[]; reload: () => Promise<void> }) {
  const [query, setQuery] = useState('')

  return (
    <iOS.NavigationStack
      style={{ flex: 1 }}
      swiftStyle={{ searchable: { value: query, onChange: setQuery } }}
    >
      <iOS.List
        listStyle="plain"
        style={{ flex: 1 }}
        swiftStyle={{ refreshable: reload }}
      >
        {items
          .filter((item) => item.includes(query))
          .map((item) => (
            <iOS.Text key={item} text={item} />
          ))}
      </iOS.List>
    </iOS.NavigationStack>
  )
}
```

The search field lives in the stack's toolbar, so a standalone list shows none.
The query stays in React state and the list renders the filtered rows.

### Row modifiers

Use a row's `swiftStyle` for SwiftUI row modifiers such as `listRowInsets`,
`listRowSeparator`, and `listRowSeparatorTint`. Modifiers apply in object
order, so put `listRowSeparatorTint` before `listRowSeparator` for the tint to
take effect with the visibility.

```tsx
import { iOS } from 'one/ios'

function InboxRow({ unread }: { unread: boolean }) {
  return (
    <iOS.List listStyle="plain" style={{ height: 240 }}>
      <iOS.Text
        text="Inbox"
        swiftStyle={{
          listRowInsets: { edges: 'leading', length: unread ? 96 : 16 },
          listRowSeparatorTint: { color: 'red', edges: 'bottom' },
          listRowSeparator: { visibility: unread ? 'hidden' : 'visible', edges: 'bottom' },
        }}
      />
    </iOS.List>
  )
}
```

Rows also support swipe actions through
[iOS.SwipeActions](ios-groups.md#swipeactions), and an
`iOS.EditButton` composed inside the list toggles its native label between
Edit and Done. Row deletion and move actions are not exposed.

### Row background

Use `ViewSlot` with `name="listRowBackground"` to draw a SwiftUI view behind
one row. The base child is the row; `ViewSlot.Content` is the background.

```tsx
import { iOS } from 'one/ios'

function HighlightedRow() {
  return (
    <iOS.List style={{ flex: 1 }}>
      <iOS.ViewSlot name="listRowBackground">
        <iOS.Text text="Apple" />
        <iOS.ViewSlot.Content>
          <iOS.Rectangle fill="#B1DAFD" />
        </iOS.ViewSlot.Content>
      </iOS.ViewSlot>
    </iOS.List>
  )
}
```

## ScrollView

`ScrollView` scrolls its children. `axes` is `'vertical'`, `'horizontal'`, or
`'both'`; `showsIndicators` toggles the scroll indicators.

```tsx
import type { ReactNode } from 'react'
import { iOS } from 'one/ios'

function Gallery({ reload, children }: { reload: () => Promise<void>; children: ReactNode }) {
  return (
    <iOS.ScrollView axes="vertical" swiftStyle={{ refreshable: reload }}>
      {children}
    </iOS.ScrollView>
  )
}
```

A vertical scroll view takes `refreshable` for pull to refresh, and shows the
native search field when a surrounding `NavigationStack` carries `searchable`,
as with `List`.

<PropsTable
  title="Props"
  source="listTypes.ts#ScrollViewProps"
  data={[
    {
      "name": "axes",
      "type": "ScrollViewAxes",
      "default": "\"vertical\"",
      "description": "vertical, horizontal, or both."
    },
    {
      "name": "showsIndicators",
      "type": "boolean",
      "default": "true",
      "description": "Shows the scroll indicators."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "Scroll modifiers and refreshable."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The content."
    }
  ]}
/>

## ScrollViewReader

`ScrollViewReader` adapts SwiftUI's `ScrollViewReader` content builder to a
JavaScript function receiving a `ScrollViewProxy`. Give a view a `swiftStyle.id`,
then call `proxy.scrollTo(id, anchor)` to scroll the scroll view inside the
reader that contains it. The call runs on the proxy SwiftUI gave the native
reader.

```tsx
import { iOS } from 'one/ios'

function JumpToLatest({ rows }: { rows: number[] }) {
  return (
    <iOS.ScrollViewReader>
      {(proxy) => (
        <>
          <iOS.Button label="Latest" onPress={() => proxy.scrollTo('row-29', 'bottom')} />
          <iOS.ScrollView>
            {rows.map((row) => (
              <iOS.Text key={row} text={`Row ${row}`} swiftStyle={{ id: `row-${row}` }} />
            ))}
          </iOS.ScrollView>
        </>
      )}
    </iOS.ScrollViewReader>
  )
}
```

`anchor` is a SwiftUI `UnitPoint`: `'zero'`, `'center'`, `'leading'`,
`'trailing'`, `'top'`, `'bottom'`, `'topLeading'`, `'topTrailing'`,
`'bottomLeading'`, `'bottomTrailing'`, or `{ x, y }` in unit coordinates.
Omitted or `null` scrolls the least distance that reveals the view, and an ID
no view carries scrolls nothing, as in SwiftUI.

<PropsTable
  title="Props"
  source="listTypes.ts#ScrollViewReaderProps"
  data={[
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(proxy: ScrollViewProxy) => ReactNode",
      "description": "The content closure, run with the native reader proxy."
    }
  ]}
/>

<PropsTable
  title="ScrollViewProxy"
  source="listTypes.ts#ScrollViewProxy"
  data={[
    {
      "name": "scrollTo",
      "type": "(id: string, anchor?: UnitPoint | null) => void",
      "description": "Scrolls to the view whose swiftStyle.id is id."
    }
  ]}
/>

## OutlineGroup

`OutlineGroup` draws a tree as rows that expand and collapse, SwiftUI's
disclosure rows. Place it inside a `List`, `Form`, or `Section`. Give it the
tree as `data`, `idKey` for the property holding each item's id (default
`'id'`), and `childrenKey` for the property holding its child items, the way
SwiftUI's `children:` key path does. The function child returns the row for one
item and runs once per item in the tree. Native owns which rows are open; the
group has no expansion state to control.

```tsx
import { iOS } from 'one/ios'

type Folder = { id: string; name: string; folders?: Folder[] }

function Folders({ roots }: { roots: Folder[] }) {
  return (
    <iOS.List listStyle="sidebar">
      <iOS.OutlineGroup data={roots} childrenKey="folders">
        {(folder) => <iOS.Label label={folder.name} systemImage="folder" />}
      </iOS.OutlineGroup>
    </iOS.List>
  )
}
```

An item whose children property is missing or `null` is a leaf with no
disclosure indicator; an empty array is a branch with nothing in it. Ids must
be strings or numbers and unique across the whole tree, and a repeat throws.
SwiftUI's `List(data, children:)` is not a separate view here; use
`OutlineGroup` inside a `List`.

<PropsTable
  title="Props"
  source="listTypes.ts#OutlineGroupProps"
  data={[
    {
      "name": "data",
      "required": true,
      "type": "readonly Item[]",
      "description": "The root items of the tree."
    },
    {
      "name": "idKey",
      "type": "keyof Item",
      "default": "'id'",
      "description": "The property holding each item id: a string or number."
    },
    {
      "name": "childrenKey",
      "required": true,
      "type": "keyof Item",
      "description": "The property holding each item child items, or null for a leaf."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(item: Item) => ReactNode",
      "description": "The row content for one item."
    }
  ]}
/>

## Table

`Table` draws rows with several columns, SwiftUI's `Table`. On iPhone SwiftUI
shows only the first column; on iPad it shows every column with a header row.
Give it the rows as `data`, `idKey` for the property holding each row's id
(default `'id'`), and `columns`, each with an `id` and a `title`. The function
child receives a row and a column and returns the cell content, and it runs once
per row and column.

```tsx
import { useState } from 'react'
import { type TableSort } from 'one'
import { iOS } from 'one/ios'

type Person = { id: string; name: string; age: number }

const columns = [
  { id: 'name', title: 'Name' },
  { id: 'age', title: 'Age' },
]

function People({ people }: { people: Person[] }) {
  const [sort, setSort] = useState<TableSort | null>(null)
  const sorted = sort
    ? [...people].sort((a, b) => {
        const order = sort.column === 'age' ? a.age - b.age : a.name.localeCompare(b.name)
        return sort.direction === 'ascending' ? order : -order
      })
    : people
  return (
    <iOS.Table
      style={{ flex: 1 }}
      data={sorted}
      columns={columns}
      sort={sort}
      onSortChange={setSort}
    >
      {(person, column) => (
        <iOS.Text text={column.id === 'age' ? String(person.age) : person.name} />
      )}
    </iOS.Table>
  )
}
```

A table is sortable when you pass `onSortChange`: every header then sorts, `sort`
names the sorted column (or `null` for none), and a header tap calls
`onSortChange` with the column and direction. The table never reorders rows
itself; sort `data` and pass it back, and bump `revision` to take the `sort` prop
over a tap you did not accept. `sort` without `onSortChange`, or the reverse,
throws. Ids must be strings or numbers and unique among rows and among columns,
and a repeat throws. Every cell is mounted, so keep tables to the rows a screen
needs. Give the table a height, as you would a `List`. `Table` needs iOS
17.4 or newer and draws nothing on earlier systems.

<PropsTable
  title="Props"
  source="listTypes.ts#TableProps"
  data={[
    {
      "name": "data",
      "required": true,
      "type": "readonly Item[]",
      "description": "The rows."
    },
    {
      "name": "idKey",
      "type": "keyof Item",
      "default": "'id'",
      "description": "The property holding each row id: a string or number."
    },
    {
      "name": "columns",
      "required": true,
      "type": "readonly TableColumn[]",
      "description": "The columns, each with an id and a header title."
    },
    {
      "name": "sort",
      "type": "TableSort | null",
      "description": "The sorted column and its direction, or null for none. Needs onSortChange."
    },
    {
      "name": "onSortChange",
      "type": "(sort: TableSort) => void",
      "description": "Called when a header is tapped. Makes every header sort."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Bump to take the sort prop over a header tap you did not accept."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(item: Item, column: TableColumn) => ReactNode",
      "description": "The cell content for one row and column."
    }
  ]}
/>

## LazyVStack, LazyHStack

`LazyVStack` and `LazyHStack` lay children out lazily along one axis.
`LazyVStack` aligns with `'leading'`, `'center'`, or `'trailing'`;
`LazyHStack` aligns with `'top'`, `'center'`, `'bottom'`,
`'firstTextBaseline'`, or `'lastTextBaseline'`. `spacing` must be zero or more
when given; omitted, SwiftUI uses its default.

```tsx
import { iOS } from 'one/ios'

function Feed({ rows }: { rows: string[] }) {
  return (
    <iOS.ScrollView style={{ flex: 1 }}>
      <iOS.LazyVStack spacing={8}>
        {rows.map((row) => (
          <iOS.Text key={row} text={row} />
        ))}
      </iOS.LazyVStack>
    </iOS.ScrollView>
  )
}
```

<PropsTable
  title="LazyVStack"
  source="listTypes.ts#LazyVStackProps"
  data={[
    {
      "name": "alignment",
      "type": "LazyVStackAlignment",
      "default": "\"center\"",
      "description": "leading, center, or trailing."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The rows."
    }
  ]}
/>

<PropsTable
  title="LazyHStack"
  source="listTypes.ts#LazyHStackProps"
  data={[
    {
      "name": "alignment",
      "type": "LazyHStackAlignment",
      "default": "\"center\"",
      "description": "top, center, bottom, firstTextBaseline, or lastTextBaseline."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The columns."
    }
  ]}
/>

## Grids

`LazyVGrid` lays cells out in columns and `LazyHGrid` in rows. Put a lazy grid
inside a scroll view along its lazy axis. `columns` or `rows` is an array of
`GridItem` values: `fixed` needs `value`, `flexible` accepts `minimum` and
`maximum`, and `adaptive` needs `minimum` and accepts `maximum`. Items can also
set `spacing` and a two-axis `alignment`. Bounds must be zero or more, and
`maximum` must be at least `minimum`.

```tsx
import { iOS } from 'one/ios'

function PhotoGrid({ items }: { items: { id: string; title: string }[] }) {
  return (
    <iOS.ScrollView style={{ height: 200 }}>
      <iOS.LazyVGrid
        columns={[{ size: 'fixed', value: 80 }, { size: 'flexible', minimum: 80 }]}
        spacing={12}
      >
        {items.map((item) => (
          <iOS.Text key={item.id} text={item.title} />
        ))}
      </iOS.LazyVGrid>
    </iOS.ScrollView>
  )
}
```

<PropsTable
  title="LazyVGrid"
  source="gridTypes.ts#LazyVGridProps"
  data={[
    {
      "name": "columns",
      "required": true,
      "type": "readonly GridItem[]",
      "description": "One item per column."
    },
    {
      "name": "alignment",
      "type": "GridHorizontalAlignment",
      "description": "leading, center, or trailing."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between rows."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The cells."
    }
  ]}
/>

<PropsTable
  title="LazyHGrid"
  source="gridTypes.ts#LazyHGridProps"
  data={[
    {
      "name": "rows",
      "required": true,
      "type": "readonly GridItem[]",
      "description": "One item per row."
    },
    {
      "name": "alignment",
      "type": "GridVerticalAlignment",
      "description": "top, center, bottom, firstTextBaseline, or lastTextBaseline."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between columns."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The cells."
    }
  ]}
/>

`Grid` builds a non-lazy two-dimensional layout. Put cells in `GridRow`; a
child directly under `Grid` spans every column, following SwiftUI.
Like `ZStack`, a standalone `Grid` reports the height SwiftUI measured to
One's layout.

```tsx
import { iOS } from 'one/ios'

function Specs() {
  return (
    <iOS.Grid horizontalSpacing={16} verticalSpacing={8}>
      <iOS.GridRow>
        <iOS.Text text="Name" />
        <iOS.Text text="Value" />
      </iOS.GridRow>
      <iOS.GridRow>
        <iOS.Text text="Width" />
        <iOS.Text text="80" />
      </iOS.GridRow>
    </iOS.Grid>
  )
}
```

<PropsTable
  title="Grid"
  source="gridTypes.ts#GridProps"
  data={[
    {
      "name": "alignment",
      "type": "GridAlignment",
      "default": "\"center\"",
      "description": "Cell alignment, such as topLeading or center."
    },
    {
      "name": "horizontalSpacing",
      "type": "number",
      "description": "The gap between columns."
    },
    {
      "name": "verticalSpacing",
      "type": "number",
      "description": "The gap between rows."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "GridRow children and full-width views."
    }
  ]}
/>

<PropsTable
  title="GridRow"
  source="gridTypes.ts#GridRowProps"
  data={[
    {
      "name": "alignment",
      "type": "GridVerticalAlignment",
      "description": "Vertical alignment of the row's cells."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "One cell per column."
    }
  ]}
/>

As in SwiftUI, a modifier on a `GridRow` turns the row into a single cell that
spans every column, so style the cells instead unless that is what you want.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI lists | Throws | Throws |
| Sizing | Fills its box | None | None |
| Selection | Native tags | None | None |
| Search | Native field | None | None |

## Limits and gotchas

- **Give each list container its own box.** `Form`, `List`, `ScrollView`, and
  `ScrollViewReader` fill the space they are given; nesting one inside a stack
  throws.
- **Selection tags must be unique strings.** The `selection` array and the
  native proposal are both checked; anything else throws.
- **`scrollTo` cannot run while the reader builds.** Call it from an event
  handler or an effect. A call from a mount effect runs when the reader
  appears; a call after unmount, a non-string ID, or an invalid anchor throws,
  as does a non-function child.
- **Grid bounds are validated.** `fixed` needs `value`, `adaptive` needs
  `minimum`, every bound must be zero or more, and `maximum` must be at least
  `minimum`.
