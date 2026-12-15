---
title: iOS Stacks
description: SwiftUI stack layout under one/ios, with HStack, VStack, ZStack, Spacer, and Slot
---

<NativeHero
  src="/native/ios-stacks.webp"
  alt="one/ios HStack, VStack, ZStack, and Spacer laying out SwiftUI views in a card"
/>

`one/ios` stacks lay out SwiftUI views the way SwiftUI does. `HStack`,
`VStack`, and `ZStack` are SwiftUI's own, with the same arguments, so the
controls they hold are measured and drawn by SwiftUI. `Spacer` pushes
siblings apart along the stack axis, and `Slot` reserves a fixed box for
ordinary elements, such as `span`, that a measured parent cannot size.

Use a stack when a card, row, or form section should look and behave like
the system's. Stacks size themselves from their content; for long or
two-dimensional content, use a container from
[iOS Lists and Forms](ios-lists.md) in its own box instead of nesting one
inside a stack.

## Usage

```tsx
import { iOS } from 'one/ios'

function WifiRow() {
  return (
    <iOS.HStack>
      <iOS.Label label="Wi-Fi" systemImage="wifi" />
      <iOS.Spacer />
      <iOS.Text text="Home" />
    </iOS.HStack>
  )
}
```

`Spacer` expands along the row and pushes the label and the value to opposite
edges. The stack reports SwiftUI's measured height, so no height is needed.

## How it works

The outermost `one/ios` view hosts its SwiftUI content in a native host
view. Nested `one/ios` children join the parent's SwiftUI tree instead of
hosting their own, so a stack of controls is a single SwiftUI tree. The
host measures that tree and reports the height to One's layout, so the
row needs no hardcoded height.

Stacks stretch to the width they are offered and size their own height. Views
that take the box they are given instead of reporting an ideal height, `Form`,
`List`, `ScrollView`, `Tabs`, `Pager`, and `NavigationStack`, throw when placed
inside a stack; each needs its own box. Children must be `one/ios` views:
raw text or ordinary elements throw, and ordinary elements belong in a
`Slot`. `one check` reports them, along with components in the same file that
render them.

## HStack, VStack

`HStack` lays children out in a row and `VStack` in a column. Each takes
SwiftUI's `alignment` and `spacing`: the alignment is a `VerticalAlignment` for
`HStack` and a `HorizontalAlignment` for `VStack`, and an unset spacing is the
system spacing between each pair of children, as in SwiftUI.

```tsx
import { iOS } from 'one/ios'

function SyncCard() {
  return (
    <iOS.VStack spacing={8} style={{ width: '100%' }}>
      <iOS.HStack>
        <iOS.Label label="Wi-Fi" systemImage="wifi" />
        <iOS.Spacer />
        <iOS.Text text="Home" />
      </iOS.HStack>
      <iOS.ProgressView value={0.4} />
    </iOS.VStack>
  )
}
```

The outer stack spaces its rows by 8 points; the inner row spreads its label
and value with a spacer, and the progress view fills the card width.

Like every view in `one/ios`, a stack takes `swiftStyle`, the SwiftUI modifiers
you would chain after it. This card gets padding, a rounded background, and a
shadow:

```tsx
<iOS.VStack
  spacing={8}
  swiftStyle={{
    padding: 16,
    background: '#F2F2F7',
    cornerRadius: 12,
    shadow: { color: 'black', radius: 6, x: 0, y: 2 },
  }}
>
  <iOS.Text text="Wi-Fi" />
  <iOS.Text text="Home" />
</iOS.VStack>
```

A measured stack reports its styled height to One's layout, so the padding
counts toward the card's size.

<PropsTable
  title="HStack props"
  source="generated/containerTypes.ts#HStackProps"
  data={[
    {
      "name": "alignment",
      "type": "HStackAlignment",
      "default": "\"center\"",
      "description": "top, center, bottom, firstTextBaseline, or lastTextBaseline."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children. Must be zero or more. Unset is the system spacing."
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
      "description": "SwiftUI views or Slot boxes."
    }
  ]}
/>

<PropsTable
  title="VStack props"
  source="generated/containerTypes.ts#VStackProps"
  data={[
    {
      "name": "alignment",
      "type": "VStackAlignment",
      "default": "\"center\"",
      "description": "leading, center, trailing, listRowSeparatorLeading, or listRowSeparatorTrailing."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children. Must be zero or more. Unset is the system spacing."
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
      "description": "SwiftUI views or Slot boxes."
    }
  ]}
/>

### Environment

SwiftUI environment modifiers in `swiftStyle` apply to the stack's whole
subtree, as they do in SwiftUI. Unknown value names throw, as do values that
need a newer iOS than the device runs.

```tsx
import { iOS } from 'one/ios'

function LargeDarkCard() {
  return (
    <iOS.VStack swiftStyle={{ colorScheme: 'dark', dynamicTypeSize: 'accessibility1' }}>
      <iOS.Label label="Favorites" systemImage="star" />
      <iOS.Text text="Every control inside inherits the scheme and type size." />
    </iOS.VStack>
  )
}
```

## ZStack

`ZStack` layers children back to front and takes the size of the largest one.
`alignment` places the smaller children within it.

```tsx
import { iOS } from 'one/ios'

function Badge() {
  return (
    <iOS.ZStack alignment="topTrailing">
      <iOS.Label label="Inbox" systemImage="tray" />
      <iOS.Text text="3" />
    </iOS.ZStack>
  )
}
```

The count floats over the label's top trailing corner, positioned by the stack
alignment.

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ZStackProps"
  data={[
    {
      "name": "alignment",
      "type": "ZStackAlignment",
      "default": "\"center\"",
      "description": "topLeading, top, topTrailing, leading, center, trailing, bottomLeading, bottom, or bottomTrailing."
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
      "description": "The layers, back to front."
    }
  ]}
/>

## Spacer

`Spacer` expands along its stack's axis and pushes its neighbors apart. It must
be inside a stack or another native container.

```tsx
import { iOS } from 'one/ios'

function PaddedRow() {
  return (
    <iOS.HStack>
      <iOS.Text text="Left" />
      <iOS.Spacer minLength={16} />
      <iOS.Text text="Right" />
    </iOS.HStack>
  )
}
```

`minLength` keeps at least 16 points between the two texts even when the row is
squeezed.

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#SpacerProps"
  data={[
    {
      "name": "minLength",
      "type": "number",
      "default": "0",
      "description": "The least space it leaves. Must be zero or more."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    }
  ]}
/>

## Slot

`Slot` reserves a fixed box inside a native container for ordinary
elements, which a measured parent cannot size.

```tsx
import { iOS } from 'one/ios'

function MixedRow() {
  return (
    <iOS.HStack>
      <iOS.Label label="Note" systemImage="star" />
      <iOS.Slot height={44} width={160}>
        <span>Ordinary content</span>
      </iOS.Slot>
    </iOS.HStack>
  )
}
```

The slot gives the `span` a 160 by 44 box inside the SwiftUI row. Width 0
fills the width the container offers, but a horizontal stack offers none,
so a slot in one needs an explicit width.

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#SlotProps"
  data={[
    {
      "name": "height",
      "required": true,
      "type": "number",
      "description": "The box height. Must be above zero."
    },
    {
      "name": "width",
      "type": "number",
      "default": "0",
      "description": "The box width. 0 fills the width offered; inside an HStack, set one."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view. Inside a `Form` or `List`, row modifiers such as `listRowInsets` and `listRowBackground` reach the hosted row."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The ordinary elements to place in the box."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI stacks | Throws | Throws |
| Sizing | From SwiftUI | None | None |
| Environment | Applied | None | None |

## Limits and gotchas

- **Greedy containers cannot live in a stack.** `Form`, `List`, `ScrollView`,
  `Tabs`, `Pager`, and `NavigationStack` take the box they are given instead of
  reporting an ideal height, so placing one inside a stack throws. Give it its
  own box.
- **Children must be `one/ios` views.** Raw text, numbers, and ordinary
  elements throw; fragments are checked too. Wrap ordinary elements in a
  `Slot`.
- **`Spacer` and `Slot` need a container.** Rendering either outside a native
  container throws.
- **Environment values need a supported iOS.** Each style name is checked
  against the device version, so a value from a newer SDK throws on an older
  phone.
