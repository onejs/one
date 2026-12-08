---
title: useTabs
---

`useTabs` returns the tabs of the nearest `<Tabs>`, so you can draw your own web tab bar.

On web, `<Tabs>` draws a default tab bar. See [headless web navigators](guides-headless-web.md) for more patterns.

## Usage

Render your component inside `<Tabs>`. It replaces the default tab bar on web and is ignored on native, so one layout file serves both:

```tsx
// app/(tabs)/_layout.tsx
import { Link, Tabs, useTabs } from 'one'

function WebTabBar() {
  const { screens, focused } = useTabs()

  return (
    <>
      <nav>
        {screens.map((tab) => (
          <Link
            key={tab.name}
            href={tab.href}
            className={tab.isFocused ? 'active' : undefined}
          >
            {tab.options.title}
          </Link>
        ))}
      </nav>
      {focused.element}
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

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `screens` | `ScreenEntry[]` | Every tab, in the order declared. |
| `focused` | `ScreenEntry` | The focused tab. |

`useTabs` only reads. To switch tabs, link to a tab's `href` or call `router.navigate(href)`. It throws outside a `<Tabs>`.

Because `useTabs` returns the full navigator state, it re-renders whenever any route inside `<Tabs>` changes. Keep it in custom tab bars; inside screens, sidebars, or list items, use [`useIsFocused()`](hooks-useIsFocused.md) for visibility or [`useRouteValues()`](hooks-useRouteValues.md) (or a `one/values` signal) for active-item state instead of subscribing to `useTabs()`.

`ScreenEntry` has the same fields as in [`useStack`](hooks-useStack.md#return-value): `key`, `name`, `params`, `href`, `isFocused`, `options`, `element`.

## Hidden tabs

A custom tab bar decides which tabs it renders. The example above renders only `focused.element`, so switching tabs unmounts the previous one. To keep a tab's state, keep rendering its `element` and hide it yourself. The default tab bar mounts each tab the first time it is focused and then applies the tab's [`inactive`](routing.md#hidden-screens) mode, `'pause'` unless set.

## Related

- [`<Tabs />`](components-Tabs.md)
- [useRouteValues](hooks-useRouteValues.md)
- [useIsFocused](hooks-useIsFocused.md)
- [useDrawer](hooks-useDrawer.md)
- [Headless web navigators](guides-headless-web.md)
