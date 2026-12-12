---
title: "<Drawer />"
description: "Drawer layout navigator: you draw the drawer, One tracks its screens and open state with useScreen."
---

`<Drawer />` is a layout navigator for apps with a slide-out menu. It tracks the layout's screens and whether the drawer is open; you draw the drawer itself with [`useScreen`](hooks-useScreen.md). Import it from `one/router`.

With no custom child, `<Drawer>` renders only the focused screen, on every platform.

## Usage

```tsx fileName=routes/_layout.tsx
import { Link, useScreen } from 'one'
import { Drawer } from 'one/router'

function DrawerLayout() {
  const { screens, focused, drawer } = useScreen()

  return (
    <div style={{ display: 'flex', minHeight: '100vh' }}>
      <aside>
        <button type="button" onClick={drawer?.toggle}>
          Menu
        </button>
        {drawer?.isOpen && (
          <nav style={{ display: 'flex', flexDirection: 'column', gap: 8 }}>
            {screens.map((screen) => (
              <Link key={screen.key} href={screen.href} onClick={drawer.close}>
                {screen.options.title ?? screen.name}
              </Link>
            ))}
          </nav>
        )}
      </aside>
      <main style={{ flex: 1 }}>{focused?.element}</main>
    </div>
  )
}

export default function Layout() {
  return (
    <Drawer>
      <Drawer.Screen name="index" options={{ title: 'Home' }} />
      <Drawer.Screen name="settings" options={{ title: 'Settings' }} />
      <DrawerLayout />
    </Drawer>
  )
}
```

A component inside `<Drawer>` that is not a `Drawer.Screen` or `Drawer.Protected` replaces the default rendering.

## Props and subcomponents

| API | Type | Default | Description |
| --- | --- | --- | --- |
| `defaultStatus` | `'open' \| 'closed'` | `'closed'` | Whether the drawer starts open. |
| `initialRouteName` | `string` | | Screen to fall back to when a protected screen is denied. |
| `screenOptions` | options or `(props) => options` | | Options applied to every screen. |
| `Drawer.Screen` | Component | | Declares a screen: `name`, `options`, `initialParams`, `listeners`. |
| `Drawer.Protected` | Component | | Hides its screens while `guard` is `false`; see [`<Protected />`](components-Protected.md). |

Moving to another screen resets the drawer to closed. While the drawer differs from `defaultStatus`, Back (the browser button or the Android back button) restores it instead of leaving the route.
