---
title: "<UI.SafeArea.View />"
description: "Keep screen headers, footers, and content clear of notches, Dynamic Island, status bars, and home indicators."
---

`UI.SafeArea.View` keeps its children clear of the notch, Dynamic Island, status bar and home indicator by adding the safe-area insets as padding. It reads the window insets on native and the CSS `env(safe-area-inset-*)` values on web.

## Usage

```tsx fileName=routes/_layout.tsx
import { Slot } from 'one'
import * as UI from 'one/ui'

export default function Layout() {
  return (
    <UI.SafeArea.View style={{ flex: 1 }}>
      <Slot />
    </UI.SafeArea.View>
  )
}
```

It lays out like a React Native `View` on every platform: a flex column, so a child with `flex: 1` fills it. Set `display` or `flexDirection` in `style` to change that.

## Props

| Prop | Type | Default | Description |
| --- | --- | --- | --- |
| `mode` | `'padding' \| 'margin'` | `'padding'` | Apply the insets as padding or as margin. |
| `edges` | `Edge[]` or `{ [edge]: 'additive' \| 'maximum' \| 'off' }` | All four edges, additive | Which edges get insets. In the object form, `'additive'` adds the inset to your own padding or margin on that side, `'maximum'` uses whichever is larger, and a missing edge is `'off'`. |
| `style` | `One.CSSProperties` | | Portable inline styles. |

```tsx
<UI.SafeArea.View edges={['top', 'bottom']} style={{ flex: 1 }}>
  <main>Content</main>
</UI.SafeArea.View>
```

## Reading insets directly

Use `useSafeAreaInsets()`, `useSafeAreaFrame()`, and `useSafeAreaCornerRadius()` from `one` for custom layouts, or use CSS `env(safe-area-inset-top)` and `env(safe-area-inset-bottom)` directly in styles:

```tsx
import { useSafeAreaInsets } from 'one'

export function ScreenHeader({ title }: { title: string }) {
  const insets = useSafeAreaInsets()
  return (
    <header style={{ paddingTop: insets.top, paddingInline: 16 }}>
      <h1>{title}</h1>
    </header>
  )
}
```

One mounts the root safe-area provider on every platform. Mount another `UI.SafeArea.Provider` only when a modal or portal subtree needs an isolated coordinate space.
