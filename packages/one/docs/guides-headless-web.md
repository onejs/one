---
title: "Headless web navigators"
description: "Use Stack, Tabs, and Drawer natively on mobile while rendering zero-overhead headless chrome on web."
---

On the web, `<Stack>`, `<Tabs>` and `<Drawer>` are headless: they render only the focused route, with no tab bar, header, sidebar or wrapper styles. On iOS and Android the same layout renders native navigation chrome.

```tsx fileName=routes/(tabs)/_layout.tsx
import { Tabs } from 'one'

export default function Layout() {
  return (
    <Tabs>
      <Tabs.Screen name="home" options={{ title: 'Home' }} />
      <Tabs.Screen name="feed" options={{ title: 'Feed' }} />
    </Tabs>
  )
}
```

## Default web behavior

| Navigator | Default web behavior |
| --- | --- |
| `<Stack>` | Renders the focused screen. A screen with a `presentation` (`'sheet'`, `'modal'`, `'formSheet'`) renders as a modal through [`<Presentations />`](components-Presentations.md). |
| `<Tabs>` | Renders the focused tab's screen, with no tab bar. |
| `<Drawer>` | Renders the focused screen; [`useScreen()`](hooks-useScreen.md) gives `drawer.isOpen`, `open`, `close`, and `toggle`. |
| `<Slot>` | Renders the matched child, on every platform. |

## Keeping screens mounted

A screen that is not focused follows its [`inactive` mode](routing.md#hidden-screens). With `'pause'` or `'keep'` it keeps its DOM and React state, and `'unmount'` drops it:

```tsx
<Stack.Screen name="settings" options={{ inactive: 'pause' }} />
```

## Custom web chrome in the same layout file

Put your own component inside `<Tabs>`, `<Stack>` or `<Drawer>`. A child that is not navigator configuration (`Screen`, `Protected`, `Stack.Header`, `Stack.Toolbar`) replaces the headless default on the web and is ignored on native:

```tsx fileName=routes/(tabs)/_layout.tsx
import { Link, Tabs, useScreen } from 'one'

function WebTabBar() {
  const { screens, focused } = useScreen()

  return (
    <div>
      <nav style={{ display: 'flex', gap: 12, padding: 12 }}>
        {screens.map((tab) => (
          <Link
            key={tab.name}
            href={tab.href}
            aria-current={tab.isFocused ? 'page' : undefined}
          >
            {tab.options.title ?? tab.name}
          </Link>
        ))}
      </nav>
      <main>{focused?.element}</main>
    </div>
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

[`useScreen()`](hooks-useScreen.md) reads the nearest navigator's screens inside any of them.

## Header items

`Stack.Toolbar` items become the native header's buttons and menus. On web, read them from the focused screen and draw them in your own header:

```tsx fileName=routes/_layout.tsx
import { One, Stack, useScreen } from 'one'

function WebHeader() {
  const { focused } = useScreen()
  const context = { canGoBack: false, tintColor: 'currentColor' }
  const items = focused?.options.unstable_headerRightItems?.(context) ?? []

  return (
    <>
      <header style={{ display: 'flex', gap: 8, padding: 12 }}>
        <h1 style={{ flex: 1 }}>{focused?.options.title}</h1>
        {items.map((item) =>
          item.type === 'button' ? (
            <button
              key={item.identifier}
              type="button"
              disabled={item.disabled}
              aria-label={item['aria-label']}
              onClick={item.onClick}
            >
              {item.label}
            </button>
          ) : null
        )}
      </header>
      {focused?.element}
    </>
  )
}

export default function Layout() {
  return (
    <Stack>{One.platform === 'web' && <WebHeader />}</Stack>
  )
}
```

## Sheets and modals on web

Mount [`<Presentations />`](components-Presentations.md) in your root `_layout.tsx` and wire `sheet` and `modal` to `Sheet` and `Dialog` from `one/ui`. Then `<Stack.Screen options={{ presentation: 'sheet' }} />` presents native sheets on iOS and Android and accessible overlays on the web.
