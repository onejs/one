---
title: useWindowValues
description: "Read the window's width and height as reactive one/values signals without per-pixel resize re-renders."
---

`useWindowValues()` returns the current window's `width` and `height` as read-only [`one/values`](styling.md#reactive-values) signals. Calling `useWindowValues()` never re-renders the caller on resize. On native (iOS, macOS, Android, Linux, Windows), `width` and `height` come directly from the engine's per-window platform value slots so `motion` bindings update on the compositor without running JavaScript.

## Breakpoints without per-pixel re-renders

Derive a boolean with `useDerive` and read it with `useCurrent` so React only re-renders when the window crosses your threshold:

```tsx fileName=components/ResponsiveShell.tsx
import { useWindowValues } from 'one'
import { useCurrent, useDerive } from 'one/values'
import type { ReactNode } from 'react'

export function ResponsiveShell({
  sidebar,
  children,
}: {
  sidebar: ReactNode
  children: ReactNode
}) {
  const { width } = useWindowValues()
  const wide = useCurrent(useDerive(() => width.get() >= 768, [width]))

  return (
    <div style={{ display: 'flex', flex: 1 }}>
      {wide ? sidebar : null}
      <main style={{ flex: 1 }}>{children}</main>
    </div>
  )
}
```

## Driving motion from window size

Compose `width` or `height` with `Values` operators and bind through `motion` for zero-render layout animations during live window resizes:

```tsx fileName=components/DrawerOverlay.tsx
import { useWindowValues } from 'one'
import { Values } from 'one/values'
import { useMemo } from 'react'

export function DrawerOverlay() {
  const { width } = useWindowValues()
  const drawerWidth = useMemo(
    () => Values.clamp(Values.multiply(width, 0.3), 240, 360),
    [width],
  )

  return <aside motion={{ width: drawerWidth }} />
}
```

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `width` | `Value<number>` | Window width in points / CSS pixels. |
| `height` | `Value<number>` | Window height in points / CSS pixels. |

On web, `width` and `height` start at `0` during SSR and hydration so the server HTML matches, then update. A component that mounts later reads the window's size on its first render. Both values update atomically inside `Values.batch` on viewport resize. On native, each window exposes its own live platform values immediately on mount.

## Choosing between viewport hooks

| Hook | Re-renders when | Best for |
| --- | --- | --- |
| [`useWindowSize`](native/app-state.md#viewport-motion-and-appearance-hooks) | Every width or height pixel change | Rare components whose JSX needs exact numeric dimensions |
| `useWindowValues` | Never (only when a derived `useCurrent` flips) | Responsive breakpoints, desktop window resizing, and `motion` bindings |
| [`useKeyboardValues`](native/app-state.md#onekeyboard-and-usekeyboardvalues) | Never | Tracking the on-screen keyboard frame as `one/values` |

## Related

- [App State](native/app-state.md): `useWindowSize`, `useKeyboardValues`, and `useScrollOffset`
- [useRouteValues](hooks-useRouteValues.md): active route pathname, href, and params as `one/values`
- [Styling, values, and gestures](styling.md#reactive-values): `Values`, `useDerive`, `useCurrent`, and `motion`
