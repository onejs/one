---
title: useStack
---

`useStack` returns the screens of the nearest `<Stack>`, so you can draw your own web stack: header, back button, transitions.

On web, `<Stack>` renders just the focused screen by default. See [headless web navigators](guides-headless-web.md) for more patterns.

## Usage

Render your component inside `<Stack>`. It replaces the default rendering on web and is ignored on native, so one layout file serves both:

```tsx
// app/_layout.tsx
import { Stack, useRouter, useStack } from 'one'

function WebStackLayout() {
  const { screens, focused } = useStack()
  const router = useRouter()

  return (
    <>
      {screens.length > 1 && <button onClick={router.back}>← Back</button>}
      <h1>{focused.options.title}</h1>
      {focused.element}
    </>
  )
}

export default function Layout() {
  return (
    <Stack>
      <Stack.Screen name="index" options={{ title: 'Feed' }} />
      <Stack.Screen name="[id]" options={{ title: 'Post' }} />
      <WebStackLayout />
    </Stack>
  )
}
```

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `screens` | `ScreenEntry[]` | The screens in the stack, bottom first. |
| `focused` | `ScreenEntry` | The focused screen. |

`useStack` only reads. Navigate with [`useRouter`](hooks-useRouter.md) or [`Link`](components-Link.md); every entry has an `href`. It throws outside a `<Stack>`.

### `ScreenEntry`

| Property | Type | Description |
| --- | --- | --- |
| `key` | `string` | Unique per screen instance. |
| `name` | `string` | The screen name: the route file path in the layout folder, without the extension. |
| `params` | `object` | The route's params. |
| `href` | `string` | The screen's URL path. |
| `isFocused` | `boolean` | Whether this is the focused screen. |
| `options` | `object` | The screen's options: `screenOptions`, then the `Stack.Screen` options, then options the page set itself. |
| `element` | `ReactElement` | The screen's content. Rendering it mounts the route. |

## Presentation screens

Screens with a `presentation` option (`sheet`, `modal`, `formSheet` and so on) are in `screens` with the pushed screens. Check `options.presentation` to treat them differently, or let the default rendering and [`<Presentations />`](components-Presentations.md) handle them.

## Related

- [`<Stack />`](components-Stack.md)
- [`<Presentations />`](components-Presentations.md)
- [Headless web navigators](guides-headless-web.md)
