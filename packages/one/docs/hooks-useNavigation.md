---
title: "useNavigation"
description: "The navigator object for the current screen: focus events, screen options, and parent navigators."
---

`useNavigation(parent?)` returns the navigator object for the current screen. Use [`useRouter()`](hooks-useRouter.md) to navigate and [`useBlocker()`](hooks-useBlocker.md) to guard unsaved changes; use `useNavigation` for screen events, screen options and parent navigators.

## Events

`addListener(event, listener)` returns an unsubscribe function. Events include `'focus'`, `'blur'`, `'beforeRemove'` and `'state'`, plus `'transitionStart'`, `'transitionEnd'`, `'gestureCancel'`, `'sheetDetentChange'` and `'tabPress'` where the navigator emits them.

```tsx
import { useNavigation } from 'one'
import { useEffect } from 'react'

export function ProfileScreen() {
  const navigation = useNavigation()

  useEffect(() => {
    const unsubscribeFocus = navigation.addListener('focus', () => {
      // screen became active
    })
    const unsubscribeBlur = navigation.addListener('blur', () => {
      // screen lost focus
    })
    return () => {
      unsubscribeFocus()
      unsubscribeBlur()
    }
  }, [navigation])

  return <main>Profile</main>
}
```

## Screen options

`setOptions` merges options into the current screen's, over its `Stack.Screen` options:

```tsx
import { useNavigation } from 'one'
import { useEffect } from 'react'

export function ChatScreen({ title }: { title: string }) {
  const navigation = useNavigation()

  useEffect(() => {
    navigation.setOptions({ title })
  }, [navigation, title])

  return <main>{title}</main>
}
```

## Parent navigators

Pass a layout's route path, or a path relative to the current layout, to get that navigator. It throws if no enclosing layout matches:

```tsx
const tabsNavigation = useNavigation('/(tabs)')
const parentNavigation = useNavigation('../')
```

## Members

`navigate`, `push` and `replace` (a screen name with params, or an href), `goBack`, `canGoBack`, `setParams`, `setOptions`, `getState`, `getId`, `getParent`, `isFocused`, `dispatch`, `addListener`, `clearHistory`.

## Related hooks

- [`useRouter`](hooks-useRouter.md): navigation functions
- [`useFocusEffect`](hooks-useFocusEffect.md): run an effect while the screen is focused
- [`useBlocker`](hooks-useBlocker.md): block navigation with a confirmation
- `useRootNavigationState()`: the root navigation state (`index`, `routes`)
