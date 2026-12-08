---
title: "App State"
description: "App lifecycle, URL linking, keyboard values, focus scopes, and appearance and viewport hooks."
---

The services on this page work on every platform: the app's lifecycle (`One.AppState`), URLs (`One.Linking`), the on-screen keyboard (`One.Keyboard`), keyboard focus (`UI.Focus`), and hooks for the window, motion and color scheme.

## `One.AppState`

Tells you whether the app is in the foreground (`'active'`), in the background (`'background'`), between the two (`'inactive'`), or running inside an extension (`'extension'`). On web it follows `document.visibilityState`: `'background'` while the page is hidden, `'active'` otherwise.

```tsx fileName=components/SyncOnForeground.tsx
import { One } from 'one'
import { useEffect } from 'react'

export function SyncOnForeground({ onResume }: { onResume: () => void }) {
  useEffect(() => {
    return One.AppState.subscribe((next) => {
      if (next === 'active') onResume()
    })
  }, [onResume])

  return null
}
```

| Method | Signature | Description |
| --- | --- | --- |
| `current` | `() => ApplicationState \| null` | The state now: `'active'`, `'background'`, `'inactive'`, `'unknown'`, or `'extension'`. |
| `get` | `() => Promise<ApplicationState \| null>` | The same, as a promise. |
| `subscribe` | `(listener: (state: ApplicationState) => void) => () => void` | Calls `listener` on each change. Returns the unsubscribe function. |

## `One.Linking`

Reads the launch URL, opens URLs outside the app, and reports incoming links. On web, `initialURL` is the page URL, `open` opens a new tab, and `subscribe` fires on history navigation (`popstate`).

```ts fileName=lib/linking.ts
import { One } from 'one'

export async function openDocs() {
  await One.Linking.open('https://onestack.dev/docs/introduction')
}

export function watchDeepLinks(onUrl: (url: string) => void) {
  void One.Linking.initialURL().then((url) => {
    if (url) onUrl(url)
  })
  return One.Linking.subscribe(onUrl)
}
```

## `One.Keyboard` and `useKeyboardValues`

`useKeyboardValues()` returns the keyboard's `height` in points, its `progress` from 0 to 1 while it moves, and `visible` (1 or 0) as values. Bind them through `motion` and a view follows the keyboard without a React render. On web you can instead set `navigator.virtualKeyboard.overlaysContent = true` and use `env(keyboard-inset-height)` in CSS.

```tsx fileName=components/ComposerBar.tsx
import { useMemo } from 'react'
import { One } from 'one'
import { Values, useKeyboardValues } from 'one/values'

export function ComposerBar() {
  const { height } = useKeyboardValues()
  const lift = useMemo(() => Values.multiply(height, -1), [height])

  return (
    <div style={{ display: 'flex', gap: 8 }} motion={{ translateY: lift }}>
      <input placeholder="Write a reply" style={{ flex: 1 }} />
      <button type="button" onClick={() => One.Keyboard.dismiss()}>
        Hide
      </button>
    </div>
  )
}
```

`One.Keyboard` has `dismiss()`, `refocus()`, and `onEvent(name, listener)` for `keyboardWillShow`, `keyboardDidShow`, `keyboardWillHide`, `keyboardDidHide`, `keyboardWillChangeFrame`, and `keyboardDidChangeFrame`.

## `UI.Focus`

Keeps keyboard focus inside a region and moves it with the arrow keys:

| API | Behavior |
| --- | --- |
| `UI.Focus.Scope` | Keeps `Tab` and `Shift+Tab` inside its children (`contain`), focuses its first element on mount (`autoFocus`), and returns focus to the previous element on unmount (`restore`). All three default to `false`. |
| `UI.Focus.Group` and `UI.Focus.Item` | Make a group one tab stop that arrow keys move through (`orientation`: `'horizontal'` by default, `'vertical'`, or `'both'`; `loop` defaults to `true`). |
| `UI.Focus.move(direction, { within?, loop? })` | Moves focus to the `'next'`, `'previous'`, `'first'`, or `'last'` focusable element, inside `within` when given. |

## Viewport, motion, and appearance hooks

| Export from `one` | Purpose |
| --- | --- |
| `useWindowSize()` | The window's `{ width, height }`, re-rendering on every change. |
| `useReducedMotion()` | Whether the system Reduce Motion setting is on, re-rendering on change. |
| `SchemeProvider` / `useUserScheme()` / `useSystemScheme()` | The user's `'system' \| 'light' \| 'dark'` choice and the system scheme. |

| Export from `one/values` | Purpose |
| --- | --- |
| [`useWindowValues()`](../hooks-useWindowValues.md) | The window's `{ width, height }` as `one/values` signals, for breakpoint `useDerive` or zero-render `motion` bindings. |
| `useScrollOffset()` | Scroll position as `one/values`, for binding without a render. |
| [`useRouteValues()`](../hooks-useRouteValues.md) | Active route `{ pathname, href, params }` as `one/values` signals. |

## Platform differences

| Service | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| `One.AppState` | UIApplication lifecycle | AppKit lifecycle | Activity lifecycle | Window lifecycle | `visibilitychange` |
| `One.Linking` | Universal links & schemes | URL schemes | App Links & intents | Desktop open | History & `window.open` |
| `One.Keyboard` | UIKit keyboard frames | Hardware keyboard | WindowInsets animation | Desktop keyboard | VisualViewport API |
| `UI.Focus` | Shared focus core | Shared focus core | Shared focus core | Shared focus core | Browser DOM focus |
