---
title: useIsFocused
---

`useIsFocused()` returns `true` while the screen it is called in is the focused one, and `false` while it is hidden, such as under a pushed screen or in an unselected tab. Inside a wide `<Split>`, a visible sidebar or content column stays focused alongside the detail screen and drops focus when collapsed or hidden (`columnVisibility="detailOnly"`). The component re-renders only when that boolean flips.

```tsx
import { useIsFocused } from 'one'

export default function ProfileScreen() {
  const isFocused = useIsFocused()

  return <p>{isFocused ? 'Screen is focused' : 'Screen is not focused'}</p>
}
```

To run an effect only while the screen is focused, use [useFocusEffect](hooks-useFocusEffect.md).
