---
title: "useHeaderHeight"
description: "The height of the native header above the current screen."
---

`useHeaderHeight()` returns the height in points of the native stack header above the current screen, including the status bar. It returns `0` when there is no header, and always on web.

```tsx fileName=routes/feed.tsx
import { useHeaderHeight } from 'one'
import * as UI from 'one/ui'

export default function FeedScreen() {
  const headerHeight = useHeaderHeight()

  return (
    <UI.Scroll style={{ flex: 1, paddingTop: headerHeight }}>
      <main style={{ padding: 16 }}>Feed content</main>
    </UI.Scroll>
  )
}
```

It does not throw outside a stack.
