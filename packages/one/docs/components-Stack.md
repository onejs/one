---
title: "<Stack />"
description: "Native push/pop navigation stack for _layout.tsx with declarative Stack.Header, Stack.Toolbar, modal sheets, and headless web mode."
---

Render `<Stack />` in a `_layout.tsx` to show its child routes as a native navigation stack on iOS and Android. On web it renders the focused screen with no header.

```tsx fileName=routes/_layout.tsx
import { Stack } from 'one'
import * as UI from 'one/ui'

export default function Layout() {
  return (
    <Stack
      screenOptions={{
        headerRight: () => (
          <UI.Button onClick={() => {}}>Settings</UI.Button>
        ),
      }}
    >
      <Stack.Screen name="index" options={{ title: 'Feed' }} />
      <Stack.Screen name="[id]" options={{ title: 'Post' }} />
      <Stack.Screen
        name="compose"
        options={{
          presentation: 'formSheet',
          headerShown: false,
        }}
      />
    </Stack>
  )
}
```

A `Stack.Screen` `name` is the route file path inside the layout folder, without the extension. For a nested index page, `name` can also be the route path, such as `posts/[id]` for `posts/[id]/index.tsx`; if both are declared, the file path wins. Render `<Stack.Screen options>` inside a page to set its options from the page itself, for example a title from loaded data.

`Stack.Screen` and `screenOptions` take the stack options documented here, and nothing else: a tab option such as `tabBarIcon` fails the type check, since the iOS native stack throws for an option it has no host for.

## Android transitions

Set `animation` in `screenOptions` for the whole stack or in a screen's `options` for that screen. For example, `options={{ animation: 'slide_from_right' }}` slides the screen in from the right and back out to the right. The header back button, `router.back()` and Android Back use the same return transition.

| `animation` | Android behavior |
| --- | --- |
| `'default'` or omitted | Material shared axis Z scales and fades between screens |
| `'slide_from_right'`, `'slide_from_left'` | Slides across the full width from the named side |
| `'slide_from_bottom'` | Slides up over the previous screen |
| `'fade_from_bottom'` | Slides up and fades using Material shared axis Y |
| `'fade'` | Crossfades between screens |
| `'none'` | Changes screens immediately |

Android treats `'ios_from_right'` and `'ios_from_left'` as the corresponding side slides. `'flip'` and `'simple_push'` use the default transition.

On Android 14 and later, predictive Back lets you preview the previous screen during a swipe. Canceling the swipe keeps the current route. If a blocker or Back handler needs to decide whether to leave, the screen stays in place until the handler allows the change.

## Header composition API

Configure the native header with `Stack.Header`:

```tsx
import { Stack } from 'one'

export default function Layout() {
  return (
    <Stack>
      <Stack.Screen name="index">
        <Stack.Header blurEffect="regular">
          <Stack.Header.Title large>Articles</Stack.Header.Title>
          <Stack.Header.SearchBar placeholder="Search..." />
        </Stack.Header>
      </Stack.Screen>

      <Stack.Screen name="[id]">
        <Stack.Header>
          <Stack.Header.Title>Article</Stack.Header.Title>
          <Stack.Header.BackButton displayMode="minimal">Back</Stack.Header.BackButton>
          <Stack.Header.Right asChild>
            <ShareButton />
          </Stack.Header.Right>
        </Stack.Header>
      </Stack.Screen>
    </Stack>
  )
}
```

| Component | Props |
| --- | --- |
| `Stack.Header` | `hidden`, `blurEffect`, `style`, `largeStyle` |
| `Stack.Header.Title` | `large` (iOS large title), `style`, `largeStyle` |
| `Stack.Header.BackButton` | `hidden`, `displayMode` (`'default' \| 'generic' \| 'minimal'`), `withMenu`, `src`, `style` |
| `Stack.Header.Left` / `Stack.Header.Right` | With `asChild`, renders the single child as the left or right header item |
| `Stack.Header.SearchBar` (also `Stack.SearchBar`) | `placeholder`, `autoCapitalize`, `onChange`, `onSearchButtonPress`, `onCancelButtonPress`, and on iOS `placement`, `hideWhenScrolling`, `obscureBackground` |

A `<Stack.Header>` directly inside `<Stack>`, outside any screen, sets the default for every screen in that stack.

## Toolbar composition API

Add native header or bottom toolbar items with `Stack.Toolbar`:

```tsx
<Stack.Screen name="index">
  <Stack.Toolbar placement="right">
    <Stack.Toolbar.Button icon="pencil" onClick={edit}>
      Edit
    </Stack.Toolbar.Button>
  </Stack.Toolbar>
</Stack.Screen>
```

`placement="left"` and `placement="right"` become navigation bar items; `placement="bottom"` (the default) is a bottom toolbar. See [Toolbar and Menus](native/toolbar.md).

## On web

On web, `<Stack>` renders the focused screen with no header, and `Stack.Toolbar` draws nothing. [Draw the header items yourself](guides-headless-web.md#header-items). A screen with a `presentation` of `'sheet'`, `'formSheet'`, `'pageSheet'` or a modal kind keeps the screen below it rendered and renders after it: inline by default, or in the sheet or dialog that a [`<Presentations />`](components-Presentations.md) supplies.

Screens below the focused one unmount by default. Set the `inactive` option to `'pause'` or `'keep'` to preserve their state; see [hidden screens](routing.md#hidden-screens).

To draw your own web chrome (headers, breadcrumbs, transitions), render a component inside `<Stack>` and read the stack with [`useScreen()`](hooks-useScreen.md). It replaces the default rendering on web and is ignored on native.
