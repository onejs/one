---
title: useDrawer
---

`useDrawer` returns the screens and open state of the nearest `<Drawer>`, so you can draw the drawer.

`<Drawer>` itself draws no drawer on any platform; without a custom child it renders just the focused screen. `Drawer` is imported from `one/router`; `useDrawer` from `one`.

## Usage

Render your component inside `<Drawer>`. It replaces the default rendering:

```tsx
// app/_layout.tsx
import { Drawer } from 'one/router'
import { Link, useDrawer } from 'one'

function DrawerLayout() {
  const { screens, focused, isOpen, close, toggle } = useDrawer()

  return (
    <>
      <button onClick={toggle}>Menu</button>

      {isOpen && (
        <nav>
          {screens.map((screen) => (
            <Link key={screen.key} href={screen.href} onClick={close}>
              {screen.options.title ?? screen.name}
            </Link>
          ))}
        </nav>
      )}

      {focused.element}
    </>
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

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `screens` | `ScreenEntry[]` | Every screen in the drawer. |
| `focused` | `ScreenEntry` | The focused screen. |
| `isOpen` | `boolean` | Whether the drawer is open. |
| `open` | `() => void` | Open the drawer. |
| `close` | `() => void` | Close the drawer. |
| `toggle` | `() => void` | Toggle the drawer. |

`ScreenEntry` has the same fields as in [`useStack`](hooks-useStack.md#return-value): `key`, `name`, `params`, `href`, `isFocused`, `options`, `element`. `useDrawer` throws outside a `<Drawer>`.

## Related

- [`<Drawer />`](components-Drawer.md)
- [useTabs](hooks-useTabs.md)
- [Headless web navigators](guides-headless-web.md)
