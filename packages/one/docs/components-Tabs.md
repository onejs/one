---
title: "<Tabs />"
description: "Tab bar layout navigator: native tabs on iOS and Android, a default or custom tab bar on web."
---

Render `<Tabs />` (also exported as `<NativeTabs />`) in a `_layout.tsx` to show its child routes as tabs: the platform tab bar on iOS and Android, and a plain tab bar on web that you can replace.

Each `Tabs.Screen` `name` is a child route file or folder in the layout folder, without the extension. One finds each tab's route and active state from the route tree.

```tsx fileName=routes/(tabs)/_layout.tsx
import { Tabs } from 'one'

export default function Layout() {
  return (
    <Tabs>
      <Tabs.Screen name="explore" options={{ title: 'Explore' }} />
      <Tabs.Screen name="profile" options={{ title: 'Profile' }} />
    </Tabs>
  )
}
```

## Native tab bar options

On iOS `<Tabs />` is a `UITabBarController`; on Android, Material bottom navigation. Set each tab's icon, action and reset behavior on its `Tabs.Screen`.

The bar stays visible on iPhone when a tab pushes a screen, including a route outside the `(tabs)` group, unless that tab shows an expanded `<Split>`. Set `hidesBottomBarWhenPushed` on that screen to hide it. A page runs behind the bar there, so pin things above it with [`useTabBarHeight()`](hooks-useTabBarHeight.md).

### Tab icons

`tabBarIcon` takes an icon component. It receives `{ color, size, focused }`:

```tsx
type IconProps = { color: string; size: number; focused: boolean }

function HomeIcon({ color, size, focused }: IconProps) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" stroke={color} strokeWidth={2}
      fill={focused ? color : 'none'}>
      <path d="M3 10.5 12 3l9 7.5V21h-6v-6H9v6H3z" />
    </svg>
  )
}

<Tabs.Screen name="index" options={{ title: 'Home', tabBarIcon: HomeIcon }} />
```

On web and in the Mac sidebar the icon renders in place, in `color`. The native tab bars on iOS and Android, and the Mac toolbar, draw it into a template image at the bar's icon size, then tint it as they tint a system icon. Only the icon's shape shows there. `focused` draws the selected tab's variant.

`tabBarIcon` also takes an image descriptor, such as `{ type: 'sfSymbol', name: 'house' }`, or a function of `{ color, size, focused }` that returns an icon element or a descriptor.

### Tab colors

`tabBarActiveTintColor` and `tabBarInactiveTintColor` color the icon and label of the selected tab and of the others. Android also draws a pill behind the selected icon, which `tabBarActiveIndicatorColor` colors. Without it the pill takes a color from the phone's wallpaper on Android 12 and later:

```tsx
<Tabs
  screenOptions={{
    tabBarStyle: { backgroundColor: '#121212' },
    tabBarActiveTintColor: '#ffffff',
    tabBarInactiveTintColor: '#a0a0a0',
    tabBarActiveIndicatorColor: '#2a2a2a',
  }}
/>
```

### Action tabs

A tab with `action` pushes that href when pressed and never becomes the selected tab. It needs no route file:

```tsx
<Tabs.Screen
  name="new"
  options={{
    title: 'New',
    action: '/compose',
    tabBarIcon: { type: 'sfSymbol', name: 'plus.circle' },
  }}
/>
```

`tabPress` listeners run first, and `event.preventDefault()` stops the push. In a custom web tab bar, the screen's `href` from [`useScreen()`](hooks-useScreen.md) is the action href, so a `Link` to it pushes it.

For a press that runs code instead of pushing a route, set `tabBarSelectionEnabled: false` and handle `tabPress`:

```tsx
<Tabs.Screen
  name="new"
  listeners={{
    tabPress() {
      openComposer()
    },
  }}
  options={{ title: 'New', tabBarSelectionEnabled: false }}
/>
```

### Other `<Tabs />` props and screen options

| Prop / Option | Behavior |
| --- | --- |
| `compactTabNames` (iOS 18+) | Tab names a compact-width tab bar shows. Omitted, it shows every tab. |
| `onNativeHandle` (iOS) | Receives the `UITabBarController` after mount and `null` when the tabs detach. |
| `options.href` | `null` leaves the screen out of the tab bar on every platform; a string sends the tab to that href instead of the screen's route. |
| `options.popToTopOnBlur` | Pops a tab's nested stack back to its root when you switch to another tab. |
| `options.inactive` | What a hidden tab does: `'pause'` (default) keeps state and stops effects, `'keep'` keeps it running, `'unmount'` drops it. See [hidden screens](routing.md#hidden-screens). |
| `Tabs.Protected` | Hides tab screens behind a condition; see [`<Protected />`](components-Protected.md). |

`Tabs.Screen` and `screenOptions` take the tab options and, for the header iOS shows above a tab, the stack's header options, `contentStyle`, the status bar options, `orientation` and `keyboardHandlingEnabled`. Any other stack option, such as `presentation`, fails the type check.

A tab is mounted the first time it is focused.

## Web tab bar

On web, `<Tabs />` renders a tab bar below the focused tab, with each tab's `tabBarIcon`, `title` and `tabBarBadge`. In a wide window it becomes a sidebar when `tabBarControllerMode` is `'tabSidebar'` or `tabBarSidebarPreferredPlacement` is `'sidebar'`. `tabBarHidden: true` hides it.

To draw your own, render a component inside `<Tabs>` that reads the tabs with [`useScreen()`](hooks-useScreen.md). It replaces the default on web and is ignored on native, so web and native share one layout file:

```tsx fileName=routes/(tabs)/_layout.tsx
import { Link, Tabs, useScreen } from 'one'

function WebTabBar() {
  const { screens, focused } = useScreen()

  return (
    <>
      <nav style={{ display: 'flex', gap: 16 }}>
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
      {focused?.element}
    </>
  )
}

export default function Layout() {
  return (
    <Tabs>
      <Tabs.Screen name="explore" options={{ title: 'Explore' }} />
      <Tabs.Screen name="profile" options={{ title: 'Profile' }} />
      <WebTabBar />
    </Tabs>
  )
}
```

For tabs inside one screen rather than between routes, use [`UI.Tabs`](ui-disclosure.md). See [headless web navigators](guides-headless-web.md) for more patterns.
