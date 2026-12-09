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
| `<Drawer>` | Renders the focused screen; [`useDrawer()`](hooks-useDrawer.md) gives `isOpen`, `open`, `close`, and `toggle`. |
| `<Slot>` | Renders the matched child, on every platform. |

## Keeping screens mounted

A screen that is not focused follows its [`inactive` mode](routing.md#hidden-screens). With `'pause'` or `'keep'` it keeps its DOM and React state, and `'unmount'` drops it:

```tsx
<Stack.Screen name="settings" options={{ inactive: 'pause' }} />
```

## Custom web chrome in the same layout file

Put your own component inside `<Tabs>`, `<Stack>` or `<Drawer>`. A child that is not navigator configuration (`Screen`, `Protected`, `Stack.Header`, `Stack.Toolbar`) replaces the headless default on the web and is ignored on native:

```tsx fileName=routes/(tabs)/_layout.tsx
import { Link, Tabs, useTabs } from 'one'

function WebTabBar() {
  const { screens, focused } = useTabs()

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
      <main>{focused.element}</main>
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

Each navigator has a matching state hook: [`useStack()`](hooks-useStack.md), [`useTabs()`](hooks-useTabs.md), and [`useDrawer()`](hooks-useDrawer.md).

## Sheets and modals on web

Mount [`<Presentations />`](components-Presentations.md) in your root `_layout.tsx` and wire `sheet` and `modal` to `Sheet` and `Dialog` from `one/ui`. Then `<Stack.Screen options={{ presentation: 'sheet' }} />` presents native sheets on iOS and Android and accessible overlays on the web.
