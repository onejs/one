---
title: Portal
description: Draw content in a host elsewhere on screen while it stays in place in the React tree
---

<NativeHero
  src="/native/portal.webp"
  alt="UI.Portal on iOS and Android: a menu declared inside one list row, drawn above the whole screen"
/>

`UI.Portal` draws its children inside a `UI.PortalHost` somewhere
else on screen, while they stay where you wrote them in the React tree. Reach
for it when content must escape its parent's clip or stacking: a menu opened
from a list row, a tooltip, a toast, a sheet drawn above everything.

Because the React tree does not change, the moved content keeps its context,
state, and event handlers. No provider is needed. It works on iOS, Android,
Linux and web. macOS has no implementation: `UI.Portal` and
`UI.PortalHost` are missing there.

## Usage

```tsx
import * as UI from 'one/ui'

function Screen() {
  return (
    <div style={{ flex: 1 }}>
      <MessageList />
      <UI.PortalHost name="overlay" style={{ position: 'absolute', inset: 0 }} />
    </div>
  )
}

function MessageRow({ menuOpen }: { menuOpen: boolean }) {
  return (
    <div style={{ overflow: 'hidden' }}>
      <RowContent />
      {menuOpen && (
        <UI.Portal hostName="overlay">
          <RowMenu />
        </UI.Portal>
      )}
    </div>
  )
}
```

The menu draws in the full-screen host, above the list and outside the row's
clip, and still reads the row's props and context.

## How it works

**Moving the content.** Hosts register by name. When a portal names a host
that is mounted, One draws the portal's content inside the host instead of
where it is written. React keeps it under the portal in its own tree, so
nothing re-mounts and no state is lost.

**Layout.** While hosted, the portal is an absolute box filling the host, so
its children lay out against the host's size: percentages and `right` and
`bottom` offsets work as if they were written inside the host, and the
source position takes no space.

**Touches.** A host never takes touches itself, so a full-screen host blocks
nothing below it; only its children and portaled content receive touches.

**Web.** The portal renders its children with React's `createPortal` into a
container element, and appends that container to the host's element. The
host takes no pointer events while its content does.

## API reference

<PropsTable
  title="UI.Portal"
  source="ui/portalTypes.ts#PortalProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The content to move."
    },
    {
      "name": "hostName",
      "type": "string",
      "description": "The host to draw in. Without it, children draw in place."
    },
    {
      "name": "name",
      "type": "string",
      "description": "A later portal with the same name replaces this one."
    }
  ]}
/>

Portal also takes `View` props, applied to the view around its children.

<PropsTable
  title="UI.PortalHost"
  source="ui/portalTypes.ts#PortalHostProps"
  data={[
    {
      "name": "name",
      "required": true,
      "type": "string",
      "description": "The name portals pass as hostName."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "The host's own content, drawn below its portals."
    }
  ]}
/>

PortalHost also takes `View` props. Its `style` sets the area portals fill.

## Platform differences

| | iOS, Android, Linux | Web |
| --- | --- | --- |
| What moves | One's native nodes | DOM nodes |
| Layout | Absolute box filling the host | CSS, absolute in the host |

## Limits and gotchas

- **Order follows mount order.** Portals draw above the host's own children,
  in the order they mounted, so the newest is on top.
- **Names replace across all hosts.** A portal is hidden while any later
  portal with the same `name` is mounted, whichever host that one targets.
  Unmount the later one and the earlier one shows again. Portals without a
  name never replace each other.
- **A missing host means in place.** If no host with that name is in a window,
  the portal draws where it is written. It moves when the host mounts, and
  moves back when the host unmounts.
- **Changing `hostName` moves, it does not re-mount.** The same views and
  state move to the new host.
- **Mount the host high enough.** A host lays content out in its own box and
  clips like any view, so a host meant for overlays belongs near the root,
  filling the screen.

## Examples

### Show a toast above every screen

```tsx
import { Slot } from 'one'
import * as UI from 'one/ui'

export default function Layout() {
  return (
    <div style={{ flex: 1 }}>
      <Slot />
      <UI.PortalHost name="toasts" style={{ position: 'absolute', inset: 0 }} />
    </div>
  )
}

function Toast({ message }: { message: string }) {
  return (
    <UI.Portal hostName="toasts" name="toast">
      <div style={{ position: 'absolute', left: 16, right: 16, bottom: 48 }}>
        <span>{message}</span>
      </div>
    </UI.Portal>
  )
}
```

The host sits in the root layout, so any screen can show a toast. Naming the
portal `toast` means a new toast hides the previous one instead of stacking,
and `bottom: 48` measures from the bottom of the host, not of the screen that
rendered it.

### Keep an open menu's state while it moves

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

function Row({ floating }: { floating: boolean }) {
  const [count, setCount] = useState(0)
  return (
    <div>
      <UI.Portal hostName={floating ? 'overlay' : undefined}>
        <button type="button" onClick={() => setCount(count + 1)}>{`Tapped ${count}`}</button>
      </UI.Portal>
    </div>
  )
}
```

Toggling `floating` moves the button between the row and the overlay host.
`count` survives because the button never unmounts.

## Migrating from react-native-teleport

Import `UI.Portal` and `UI.PortalHost` in place of the
`react-native-teleport` components, remove `PortalProvider`, and mount any
root overlay host yourself.

## Credit

The portal used with `native.reactNative: true` is adapted from
[react-native-teleport](https://github.com/kirillzyusko/react-native-teleport)
by Kiryl Ziusko.
