---
title: "useTabBarHeight"
description: "How much of the current screen the iPhone tab bar covers."
---

On iPhone a tab's page runs behind the tab bar. `useTabBarHeight()` returns how many points the bar covers at the bottom of the current screen, including the home indicator. Use it to keep something pinned above the bar:

```tsx fileName=routes/(tabs)/chat.tsx
import { useTabBarHeight } from 'one'

export default function ChatScreen() {
  const tabBarHeight = useTabBarHeight()

  return (
    <main style={{ flex: 1 }}>
      <form style={{ position: 'absolute', left: 0, right: 0, bottom: tabBarHeight, padding: 16 }}>
        <input placeholder="Message" />
      </form>
    </main>
  )
}
```

It returns `0` where no tab bar covers the screen: outside tabs, in a sheet or modal, when the bar is hidden or stands at the top or side on iPad, on Android and web, where the page ends above the bar, and on desktop. A bottom toolbar on the page is not counted.

A scroll view or list that adjusts its insets automatically already keeps its last row above the bar. With `contentInsetAdjustmentBehavior="never"`, pass the height as its bottom `contentInset`.

`useSafeAreaInsets().bottom` and `env(safe-area-inset-bottom)` cover only the home indicator. When `useTabBarHeight()` is `0`, fall back to them: `Math.max(tabBarHeight, insets.bottom)`.
