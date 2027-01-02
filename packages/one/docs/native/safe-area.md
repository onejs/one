---
title: "Safe Area"
description: "Keep content clear of the notch, Dynamic Island, status bar, and home indicator with UI.SafeArea and CSS env()."
---

The safe area is the part of the screen no system chrome covers: the status bar, the notch or Dynamic Island, the home indicator, the Android navigation bar, and display cutouts.

`UI.SafeArea.View` pads (or adds margin to) its content to keep it inside that area, `useSafeAreaInsets()` returns the insets as numbers for your own layout, and CSS `env(safe-area-inset-top)` and `env(safe-area-inset-bottom)` work in portable styles. One mounts the root safe-area provider for you on every platform.

## Usage

```tsx fileName=routes/_layout.tsx
import { Slot } from 'one'
import * as UI from 'one/ui'

export default function Layout() {
  return (
    <UI.SafeArea.View style={{ flex: 1 }} edges={['top']}>
      <Slot />
    </UI.SafeArea.View>
  )
}
```

## Props and hooks

<PropsTable
  title="UI.SafeArea.View"
  data={[
    {
      "name": "edges",
      "type": "('top' | 'right' | 'bottom' | 'left')[] | Partial<Record<Edge, 'additive' | 'maximum' | 'off'>>",
      "description": "Which edges get insets. An array lists them; an object picks a mode per edge: `additive` adds the inset to your padding, `maximum` uses the larger of the two, `off` skips it. Defaults to all four, additive."
    },
    {
      "name": "mode",
      "type": "\"padding\" | \"margin\"",
      "default": "\"padding\"",
      "description": "Apply insets as padding or margin."
    },
    {
      "name": "style",
      "type": "CSSProperties",
      "description": "Styles. Your padding or margin on an edge is combined with its inset."
    }
  ]}
/>

<PropsTable
  title="Hooks"
  data={[
    {
      "name": "useSafeAreaInsets",
      "type": "() => { top: number; right: number; bottom: number; left: number }",
      "description": "The insets of the nearest provider, in points (dp on Android, CSS px on web)."
    },
    {
      "name": "useSafeAreaFrame",
      "type": "() => { x: number; y: number; width: number; height: number }",
      "description": "The frame of the nearest provider."
    },
    {
      "name": "useSafeAreaCornerRadius",
      "type": "() => number",
      "description": "The display's corner radius, where the OS reports it."
    }
  ]}
/>

The bottom inset leaves out the iPhone tab bar. [`useTabBarHeight()`](../hooks-useTabBarHeight.md) returns what that covers.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Source | `UIView.safeAreaInsets` | `WindowInsets.Type` | CSS `env(safe-area-inset-*)` |
| First frame | Synchronous `initialWindowMetrics` | Synchronous `initialWindowMetrics` | Requires `viewport-fit=cover` in `<meta name="viewport">` |
| Keyboard | Excluded (use `One.Keyboard` / `useKeyboardValues`) | Excluded | Excluded |

## Examples

### Custom header padding

```tsx
import { useSafeAreaInsets } from 'one'
import type { ReactNode } from 'react'

export function Header({ children }: { children: ReactNode }) {
  const insets = useSafeAreaInsets()
  return (
    <header style={{ paddingTop: insets.top + 8, paddingInline: 16 }}>
      {children}
    </header>
  )
}
```

### Minimum bottom gap with `maximum`

```tsx
import * as UI from 'one/ui'
import type { ReactNode } from 'react'

export function Footer({ children }: { children: ReactNode }) {
  return (
    <UI.SafeArea.View edges={{ bottom: 'maximum' }} style={{ paddingBottom: 16 }}>
      {children}
    </UI.SafeArea.View>
  )
}
```
