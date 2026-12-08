---
title: "Layouts"
description: "Wrap routes with nested _layout.tsx files, root HTML shells, layout loaders, route groups, and native Stack, Tabs, or Drawer navigators."
---

A `_layout.tsx` in any folder of `routes/` wraps every route in that folder and below it.

<RouteTree
  routes={[
    {
      "name": "_layout.tsx",
      "description": "Root layout wrapping the whole app",
      "highlight": true
    },
    {
      "name": "index.tsx",
      "description": "Matches \"/\""
    },
    {
      "name": "blog",
      "children": [
        {
          "name": "_layout.tsx",
          "description": "Nested layout for all /blog pages",
          "highlight": true
        },
        {
          "name": "index.tsx",
          "description": "Matches \"/blog\""
        },
        {
          "name": "[slug].tsx",
          "description": "Matches \"/blog/hello\""
        }
      ]
    }
  ]}
/>

A layout renders one of these containers for its child routes:

- [`<Slot />`](components-Slot.md): renders the matched child with no navigator
- [`<Stack />`](components-Stack.md): native navigation stack on mobile, headless on web
- [`<Tabs />`](components-Tabs.md): native tab bar on mobile, headless on web
- [`<Drawer />`](components-Drawer.md): drawer navigator, headless on web

On the web, `Stack`, `Tabs` and `Drawer` are headless, so you build the navigation chrome with HTML and CSS. See [Headless web navigators](guides-headless-web.md).

## Root layout and HTML shell

`<html>`, `<head>` and `<body>` are web elements, so the document shell goes in a web root layout, `_layout.web.tsx`. Native hosts use `_layout.tsx` (or no root layout) and never see it.

```tsx fileName=routes/_layout.web.tsx
import { Slot } from 'one'

export default function RootLayout() {
  return (
    <html lang="en">
      <head>
        <meta charSet="utf-8" />
        <meta name="viewport" content="width=device-width, initial-scale=1" />
      </head>
      <body>
        <Slot />
      </body>
    </html>
  )
}
```

Set `lang` on `<html>` and include `<meta charSet="utf-8" />` to avoid hydration mismatches.

## Layout loaders

Layouts export a `loader` the same way pages do. The root layout, nested layout and page loaders run in parallel.

```tsx fileName=routes/docs/_layout.tsx
import { Slot, useLoader } from 'one'

export async function loader() {
  return {
    version: '3.0',
  }
}

export default function DocsLayout() {
  const { version } = useLoader(loader)

  return (
    <div style={{ display: 'flex' }}>
      <aside>Docs v{version}</aside>
      <main style={{ flex: 1 }}>
        <Slot />
      </main>
    </div>
  )
}
```

Navigating between sibling pages on the client does not re-run a cached layout loader. It runs again on a full page load, a direct SSR request, or `refetchLoader()`.

In a layout, read the active page's loader data with [`useMatches()`](hooks-useMatches.md) or [`usePageMatch()`](hooks-useMatches.md), and its params with [`useActiveParams()`](hooks-useActiveParams.md); `useParams()` reads only params at or above the layout's own segment.

## Route groups

A folder name in parentheses groups routes, or gives them a shared layout, without adding a URL segment:

<RouteTree
  routes={[
    {
      "name": "_layout.tsx",
      "description": "Root layout"
    },
    {
      "name": "(marketing)",
      "highlight": true,
      "children": [
        {
          "name": "_layout.tsx",
          "description": "Marketing chrome for / and /pricing"
        },
        {
          "name": "index.tsx",
          "description": "Matches \"/\""
        },
        {
          "name": "pricing.tsx",
          "description": "Matches \"/pricing\""
        }
      ]
    },
    {
      "name": "(app)",
      "highlight": true,
      "children": [
        {
          "name": "_layout.tsx",
          "description": "App shell for /inbox"
        },
        {
          "name": "inbox.tsx",
          "description": "Matches \"/inbox\""
        }
      ]
    }
  ]}
/>

## Stack inside Tabs

A common mobile pattern puts a tab bar at the root and a navigation stack inside some tabs. Split web from native with platform files (`_layout.web.tsx` and `_layout.tsx`) or `process.env.ONE_PLATFORM`:

```tsx fileName=routes/(tabs)/_layout.tsx
import { Slot, Tabs } from 'one'

export default function TabsLayout() {
  if (process.env.ONE_PLATFORM === 'web') {
    return <Slot />
  }

  return (
    <Tabs screenOptions={{ headerShown: false }}>
      <Tabs.Screen name="(feed)" options={{ title: 'Feed' }} />
      <Tabs.Screen name="notifications" options={{ title: 'Notifications' }} />
      <Tabs.Screen name="profile" options={{ title: 'Profile' }} />
    </Tabs>
  )
}
```

```tsx fileName=routes/(tabs)/(feed)/_layout.tsx
import { Slot, Stack } from 'one'

export default function FeedLayout() {
  if (process.env.ONE_PLATFORM === 'web') {
    return <Slot />
  }

  return (
    <Stack>
      <Stack.Screen name="index" options={{ title: 'Feed' }} />
      <Stack.Screen name="post-[id]" options={{ title: 'Post' }} />
    </Stack>
  )
}
```

## Native Swift layouts

With a root `_layout.swift`, SwiftUI owns the root navigation stack (`OneNavigation.shared`) and places `OneSlot()` where child Swift or TypeScript routes render. See [Routing, loaders, and deployment](routing.md#native-routes) and [Native screens](native-screens.md).
