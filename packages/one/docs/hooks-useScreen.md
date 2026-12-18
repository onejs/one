---
title: useScreen
---

`useScreen` returns the screen a component renders in, and the screens of the navigator that shows it. Use it inside a page to read the page's own name, params and options, or inside a `<Stack>`, `<Tabs>`, `<Drawer>` or `<Split>` to draw your own header, tab bar or drawer.

## Usage

Inside a screen:

```tsx
import { useScreen } from 'one'

export default function Post() {
  const { params, options } = useScreen()
  return <h1>{options.title ?? params.id}</h1>
}
```

As a custom navigator, rendered inside the navigator. It replaces the default rendering on web and is ignored on native, so one layout file serves both:

```tsx
// app/(tabs)/_layout.tsx
import { Link, Tabs, useScreen } from 'one'

function WebTabBar() {
  const { screens, focused } = useScreen()

  return (
    <>
      <nav>
        {screens.map((tab) => (
          <Link key={tab.key} href={tab.href} className={tab.isFocused ? 'active' : undefined}>
            {tab.options.title}
          </Link>
        ))}
      </nav>
      {focused?.element}
    </>
  )
}

export default function Layout() {
  return (
    <Tabs>
      <Tabs.Screen name="home" options={{ title: 'Home' }} />
      <Tabs.Screen name="feed" options={{ title: 'Feed' }} />
      <WebTabBar />
    </Tabs>
  )
}
```

A drawer reads its controls from `drawer`:

```tsx
import { Drawer } from 'one/router'
import { Link, useScreen } from 'one'

function DrawerLayout() {
  const { screens, focused, drawer } = useScreen()

  return (
    <>
      <button onClick={drawer?.toggle}>Menu</button>
      {drawer?.isOpen && (
        <nav>
          {screens.map((screen) => (
            <Link key={screen.key} href={screen.href} onClick={drawer.close}>
              {screen.options.title ?? screen.name}
            </Link>
          ))}
        </nav>
      )}
      {focused?.element}
    </>
  )
}
```

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `key` | `string` | This screen's key, the same as its entry's `key` in its navigator's `screens`. |
| `name` | `string` | This screen's name: the route file path in its layout folder, without the extension. |
| `href` | `string` | This screen's URL path. |
| `params` | `object` | This screen's params. |
| `isFocused` | `boolean` | Whether this screen is focused. |
| `options` | `object` | This screen's options: `screenOptions`, then the `Screen` options, then options the page set itself. Empty outside a navigator. Options of your own are declared on `CustomScreenOptions`; see [`<Drawer />`](components-Drawer.md#options-your-drawer-reads). |
| `screens` | `ScreenEntry[]` | The nearest navigator's screens: a stack bottom first, tabs and drawer screens in the order declared. Empty outside a navigator. |
| `focused` | `ScreenEntry \| undefined` | The nearest navigator's focused screen. |
| `drawer` | `object \| undefined` | Inside a `<Drawer>`, including screens of a navigator nested in it: `isOpen`, `open()`, `close()`, `toggle()`. |
| `split` | `object \| undefined` | Inside a `<Split>`, including screens of a navigator nested in it: `collapsed`, `columnVisibility`, `setColumnVisibility(visibility)`, `toggleSidebar()`. See [split view](native/split-view.md). |

Inside a navigator's own children, such as a custom tab bar, the screen is the layout's and `screens` are the navigator's. `useScreen` only reads; navigate with [`useRouter`](hooks-useRouter.md) or [`Link`](components-Link.md).

### `ScreenEntry`

| Property | Type | Description |
| --- | --- | --- |
| `key` | `string` | Unique per screen instance. |
| `name`, `href`, `params`, `isFocused`, `options` | | As above, for that screen. |
| `element` | `ReactElement` | The screen's content. Rendering it mounts the route. |

Screens with a `presentation` option (`sheet`, `modal`, `formSheet` and so on) are in a stack's `screens` with the pushed screens. Check `options.presentation` to treat them differently, or let the default rendering and [`<Presentations />`](components-Presentations.md) handle them.

## Hidden screens

A custom navigator decides which screens it renders. The tab bar above renders only `focused.element`, so switching tabs unmounts the previous one. To keep a screen's state, keep rendering its `element` and hide it yourself. The default tab bar mounts each tab the first time it is focused and then applies the tab's [`inactive`](routing.md#hidden-screens) mode, `'pause'` unless set.

A component that reads `screens` re-renders whenever any route inside the navigator changes. Keep that in custom navigators; for visibility elsewhere use [`useIsFocused()`](hooks-useIsFocused.md), and for active-item state [`useRouteValues()`](hooks-useRouteValues.md).

## Related

- [`<Stack />`](components-Stack.md), [`<Tabs />`](components-Tabs.md), [`<Drawer />`](components-Drawer.md)
- [Headless web navigators](guides-headless-web.md)
