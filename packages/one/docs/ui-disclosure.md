---
title: "Tabs, Presence, and Glass"
description: "Shared UI.Tabs, Accordion, Collapsible, Toolbar, Menubar, Presence exit animations, MediaViewer, and native Liquid Glass surfaces."
---

This page covers the tabs, disclosure, toolbar, exit animation, media viewer and glass controls under `one/ui`, and `iOS.GlassEffect` on iOS 26 and later.

<DocExample name="tabs-disclosure" />

## `UI.Tabs`

`UI.Tabs` switches panels within a page; the router's `<Tabs />` layout switches screens. On the web the tabs take arrow-key focus and the `Indicator` follows the active tab. On iOS the tab list is a segmented control and on Android a Material `TabLayout`.

```tsx fileName=components/DetailTabs.tsx
import * as UI from 'one/ui'
import { useState } from 'react'

export function DetailTabs() {
  const [tab, setTab] = useState('overview')

  return (
    <UI.Tabs.Root value={tab} onValueChange={setTab}>
      <UI.Tabs.List>
        <UI.Tabs.Tab value="overview">Overview</UI.Tabs.Tab>
        <UI.Tabs.Tab value="activity">Activity</UI.Tabs.Tab>
        <UI.Tabs.Indicator />
      </UI.Tabs.List>

      <UI.Tabs.Panel value="overview">
        <p>Summary metrics and configuration.</p>
      </UI.Tabs.Panel>
      <UI.Tabs.Panel value="activity">
        <p>Recent deployment events.</p>
      </UI.Tabs.Panel>
    </UI.Tabs.Root>
  )
}
```

Document tabs, such as open files or chat threads, close with `onClose`. On the web and macOS a closable tab gets a close button beside it in the `tabs.close` part, and the tab and its button share a `tabs.item` part. The button is out of the tab order: keyboard users press Delete or Backspace on the focused tab, which moves focus to the next tab, or the previous one if it was last, before `onClose` runs. The button's accessible name is "Close" plus the tab's name, or `closeLabel` if set. The iOS segmented control and the Android tab bar have no close button.

```tsx
<UI.Tabs.Tab value={file.path} onClose={() => closeFile(file.path)}>
  {fileName(file.path)}
</UI.Tabs.Tab>
```

## `UI.Accordion` and `UI.Collapsible`

`Accordion` is a set of sections that expand, one at a time or, with `multiple`, several. `Collapsible` is a single panel:

```tsx fileName=components/FaqSection.tsx
import * as UI from 'one/ui'

export function FaqSection() {
  return (
    <UI.Accordion.Root multiple defaultValue={['install']}>
      <UI.Accordion.Item value="install">
        <UI.Accordion.Header>
          <UI.Accordion.Trigger>How do I install One?</UI.Accordion.Trigger>
        </UI.Accordion.Header>
        <UI.Accordion.Panel>
          <p>Run one create my-app and start the dev server with one dev.</p>
        </UI.Accordion.Panel>
      </UI.Accordion.Item>
    </UI.Accordion.Root>
  )
}
```

## `UI.Toolbar` and `UI.Menubar`

`UI.Toolbar` is one tab stop whose arrow keys move between its `Button`, `Link` and `Input` parts, which `Group` and `Separator` arrange. `UI.Menubar` puts `Menu.Root`s in a row the same way; once one menu is open, hovering another trigger, or pressing an arrow key in the open menu, opens the next one in its place. A trigger the pointer only crosses on its way into the open menu leaves that menu open.

## `UI.Presence`

`UI.Presence` lets keyed children animate out. When a child leaves, `Presence` keeps it in place with the `hidden` attribute until its CSS exit finishes, then removes it. The exit is a transition (with `display` transitioning discretely) or a keyframe animation; the enter is `@starting-style`. If the same key comes back first, `hidden` is cleared and the transition reverses.

```tsx fileName=components/StatusBanner.tsx
import * as UI from 'one/ui'

export function StatusBanner({ visible }: { visible: boolean }) {
  return (
    <UI.Presence>
      {visible && (
        <aside key="status" style={{ padding: 12, borderRadius: 10 }}>
          All checks passed.
        </aside>
      )}
    </UI.Presence>
  )
}
```

## `UI.MediaViewer`

`UI.MediaViewer` opens a full-screen image gallery you zoom, swipe through and dismiss with the platform's gestures; on iOS it is Quick Look. Pass the `items` and wrap each thumbnail in `MediaViewer.Thumbnail` with its index. Images in a `Markdown` from `one/markdown` inside the viewer join the gallery by themselves, in document order with its thumbnails.

```tsx
<UI.MediaViewer items={photos.map((photo) => ({ url: photo.url, title: photo.caption }))}>
  {photos.map((photo, index) => (
    <UI.MediaViewer.Thumbnail key={photo.url} index={index}>
      <img src={photo.url} alt={photo.caption} width={96} height={96} />
    </UI.MediaViewer.Thumbnail>
  ))}
</UI.MediaViewer>
```

## Liquid Glass

| API | Behavior |
| --- | --- |
| `UI.Glass` (every platform) | Takes div props, `style`, `variant` (`regular` or `clear`), `interactive`, `tint`, `fallback`, and `skin`. Uses SwiftUI glass on iOS 26 and later and `NSGlassEffectView` on macOS. Everywhere else it is clear, over the element given as `fallback`, such as `<UI.Blur />`. Corners follow `borderRadius`. |
| `iOS.GlassEffect` (iOS 26+) | SwiftUI's own `GlassEffect` and `GlassEffectContainer` with `regular`, `clear`, and `identity` styles plus morphing between neighboring glass shapes. Use in `.ios.tsx` or behind `process.env.ONE_PLATFORM === 'ios'`. See [iOS Groups](native/ios-groups.md). |
| `UI.Blur` & `UI.ShaderEffect` | `UI.Blur` and `UI.EdgeFade` from [Effects](native/effects.md), or backdrop sampling in a shader with `UI.ShaderEffect` from [Graphics](graphics.md). |

## Related

- [Form controls](ui-controls.md)
- [Dialog](ui-dialog.md)
- [Sheet](ui-sheet.md)
- [Menu](ui-menu.md)
- [Effects](native/effects.md)
- [iOS Groups](native/ios-groups.md)
