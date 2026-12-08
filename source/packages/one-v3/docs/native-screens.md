---
title: Native screens
description: Route to SwiftUI and Compose views and keep One's router, layouts and state
---

A route can render a [Swift or Kotlin view](native-source.md) as its whole
screen. The router, layouts and state stay in JavaScript; the screen's
contents, including its list, title and toolbar, are SwiftUI on iOS and Compose
on Android.

```tsx
// routes/entries/index.tsx
import { useRouter } from 'one'
import { EntryList } from '../../native/views'
import { useEntries } from '../../store'

export default function EntriesScreen() {
  const router = useRouter()
  const { entries } = useEntries()
  return (
    <EntryList
      style={{ flex: 1 }}
      entries={entries}
      onSelect={(id) => router.push(`/entries/${id}`)}
    />
  )
}
```

Import each platform's view from a platform file, so one route serves both:

```ts fileName=native/views.ios.ts
export { EntryList } from './Entries.swift'
```

```ts fileName=native/views.android.ts
export { EntryList } from './Entries.kt'
```

Give the view `flex: 1` so it fills the screen; without it a SwiftUI `List`
sizes to its content and collapses. The view reports taps through callbacks and
the route calls the router, so deep links, back handling and sheets work as on
any other screen. State lives in your own store and flows in as props.

## iOS

The SwiftUI view owns the bar's contents. Its `.navigationTitle`, toolbar items
and `.searchable` move to the screen's navigation bar, and its scroll view drives
the large title. The stack only has to stay out of the way, with three options:

```tsx
<Stack
  screenOptions={
    process.env.ONE_PLATFORM === 'ios'
      ? { headerTransparent: true, headerBackButtonDisplayMode: 'minimal' }
      : { headerShown: false }
  }
>
  <Stack.Screen name="index" options={{ title: 'Entries', headerLargeTitleEnabled: true }} />
</Stack>
```

- `headerTransparent` lets the view's scroll content run under the bar.
- `headerBackButtonDisplayMode: 'minimal'` shows the chevron alone, as UIKit does.
- `headerLargeTitleEnabled` turns on the large title for a list screen.

## Android

Compose draws the app bar, so hide the stack's header with
`headerShown: false` and put a `TopAppBar` in the composable. The status bar
icons follow the system appearance, as in a native app; `statusBarStyle` only
applies on iOS.

## Props and cost

Props cross as JSON. A view's first update sends every prop; later updates send
only the props that changed. For an array of 32 or more items, only the items
whose objects changed are sent. Items are compared by identity, so replace an
item with a new object to change it and keep unchanged items as the same
objects. The native view keeps its decoded props between updates, so one
changed row in a 2,000-row list costs about one row, not 2,000. If native ever misses
an update, it asks for every prop again and the next render sends them.
