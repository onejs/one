---
title: Pager
description: Swipe between pages on iOS, Android, and web
---

<NativeHero
  src="/native/pager.webp"
  alt="UI.Pager on iOS and Android, held mid swipe between two pages"
/>

`UI.Pager` shows one child view per page and swipes between them, for
onboarding flows, image galleries, and tabbed content you swipe through. It is
a paging `UIScrollView` on iOS, Jetpack `ViewPager2` on Android, and a CSS
scroll snap container on web. macOS and Linux have no implementation:
`UI.Pager` is missing there.

Every page stays mounted in the React tree, so state and context survive a
swipe. The props, events, and ref match `react-native-pager-view`. For
SwiftUI pages inside a SwiftUI layout, use
[iOS.Pager](ios-tabs-pager.md) instead.

## Usage

```tsx
import * as UI from 'one/ui'

function Welcome() {
  return (
    <UI.Pager style={{ flex: 1 }}>
      <div key="hello"><span>Hello</span></div>
      <div key="sync"><span>Sync your notes</span></div>
      <div key="done"><span>All set</span></div>
    </UI.Pager>
  )
}
```

Each direct child is one page and fills the pager. Give the pager a size and
each page a stable `key`.

## How it works

The pager hands each child to a native container as one page, sized to fill
it. Its props are checked in JavaScript first, so a
bad value throws during render on every platform.

| Platform | Implementation |
| --- | --- |
| iOS | Places pages side by side in a `UIScrollView` with paging enabled. The scroll view is one page plus `pageMargin` wide, so each page snaps into view and the margin shows only mid-swipe. Progress is the scroll offset divided by that stride, sent on every scroll frame. |
| Android | Gives pages to `ViewPager2` through a `RecyclerView` adapter that never recycles them, so each page keeps its native views. Margins are a page transformer. When pagers nest, the inner one keeps the swipe until it can scroll no further in that direction, then hands it to the outer one. |
| Web | Lays pages out in a scroll container with mandatory scroll snap and reads progress from the scroll position. |

The ref's methods act on the native view directly, without a render.

## API reference

<PropsTable
  title="UI.Pager"
  source="ui/pagerTypes.ts#PagerProps"
  data={[
    {
      "name": "children",
      "type": "ReactNode",
      "description": "One React Native element per page. Each child fills the pager. Anything other than an element throws."
    },
    {
      "name": "initialPage",
      "type": "number",
      "default": "0",
      "description": "The page shown on mount. Later changes are ignored; use the ref to move."
    },
    {
      "name": "scrollEnabled",
      "type": "boolean",
      "default": "true",
      "description": "Allows user swipes. The ref methods still move pages when it is false."
    },
    {
      "name": "orientation",
      "type": "\"horizontal\" | \"vertical\"",
      "default": "\"horizontal\"",
      "description": "The swipe axis."
    },
    {
      "name": "layoutDirection",
      "type": "\"ltr\" | \"rtl\"",
      "default": "\"ltr\"",
      "description": "Horizontal page order. Indices keep child order, so page 0 sits on the right in rtl."
    },
    {
      "name": "pageMargin",
      "type": "number",
      "default": "0",
      "description": "Gap between pages, visible only during a swipe. Must be zero or more."
    },
    {
      "name": "keyboardDismissMode",
      "type": "\"none\" | \"on-drag\"",
      "default": "\"none\"",
      "description": "With on-drag, starting a swipe dismisses the keyboard."
    },
    {
      "name": "overdrag",
      "type": "boolean",
      "default": "false",
      "description": "iOS only. Lets the first and last pages bounce past the edge."
    },
    {
      "name": "offscreenPageLimit",
      "type": "number",
      "description": "Android only. Pages kept laid out on each side of the current page: -1 for the ViewPager2 default, or a positive integer."
    },
    {
      "name": "overScrollMode",
      "type": "\"auto\" | \"always\" | \"never\"",
      "default": "\"auto\"",
      "description": "Android only. The edge glow at the first and last pages."
    }
  ]}
/>

The pager also takes `View` props; `style` sizes it.

<PropsTable
  title="Events"
  source="ui/pagerTypes.ts#PagerProps"
  data={[
    {
      "name": "onPageScroll",
      "type": "(event: PagerScrollEvent) => void",
      "description": "Every scroll frame during a drag or an animated settle, and once with offset 0 when a settle lands."
    },
    {
      "name": "onPageSelected",
      "type": "(event: PagerSelectedEvent) => void",
      "description": "Once on mount with the initial page, then whenever the selected page changes."
    },
    {
      "name": "onPageScrollStateChanged",
      "type": "(event: PagerScrollStateEvent) => void",
      "description": "The scroll state changes between idle, dragging, and settling."
    }
  ]}
/>

Every event has the shape `{ nativeEvent }`:

<PropsTable
  title="PagerScrollEvent"
  source="ui/pagerTypes.ts#PagerScrollEvent.nativeEvent"
  data={[
    {
      "name": "position",
      "type": "number",
      "description": "The page at or before the current scroll position."
    },
    {
      "name": "offset",
      "type": "number",
      "description": "Progress from position toward the next page, from 0 up to 1."
    }
  ]}
/>

<PropsTable
  title="PagerSelectedEvent"
  source="ui/pagerTypes.ts#PagerSelectedEvent.nativeEvent"
  data={[
    {
      "name": "position",
      "type": "number",
      "description": "The selected page."
    }
  ]}
/>

<PropsTable
  title="PagerScrollStateEvent"
  source="ui/pagerTypes.ts#PagerScrollStateEvent.nativeEvent"
  data={[
    {
      "name": "pageScrollState",
      "type": "\"idle\" | \"dragging\" | \"settling\"",
      "description": "dragging while a finger moves the pager, settling while it animates to a page, idle once it rests."
    }
  ]}
/>

<PropsTable
  title="PagerRef"
  source="ui/pagerTypes.ts#PagerRef"
  data={[
    {
      "name": "setPage",
      "type": "(index: number) => void",
      "description": "Animates to a page. Fires onPageScrollStateChanged with settling, then idle."
    },
    {
      "name": "setPageWithoutAnimation",
      "type": "(index: number) => void",
      "description": "Jumps to a page with no animation."
    },
    {
      "name": "setScrollEnabled",
      "type": "(enabled: boolean) => void",
      "description": "Allows or blocks user swipes without a render. The next change to the scrollEnabled prop replaces it."
    },
    {
      "name": "getNativeScrollRef",
      "type": "() => HostInstance | HTMLElement | null",
      "description": "Returns the view that owns the pager's pan, as React Native's ScrollView does, so react-native-gesture-handler can wrap the pager in Gesture.Native() and relate other gestures to its swipe."
    }
  ]}
/>

An index must be a nonnegative integer; anything else throws. An index past
the last page does nothing. A call made before the pager lays out moves it to
that page on first layout.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Native view | Paging `UIScrollView` | `ViewPager2` | CSS scroll snap |
| Pages attached | All | Offscreen page limit | All |
| At the first and last page | Bounces with overdrag | Glow, per overScrollMode | Scroll stays in the pager |

## Limits and gotchas

- **Each page is one child.** Wrap each page's content in one element, such
  as a `div`, with a stable `key`.
- **`initialPage` is read once.** Later changes are ignored; move with the
  ref instead.
- **Indexes are checked.** A ref call with a negative or fractional index
  throws. An index past the last page does nothing. A call made before the
  first layout lands on that page once the pager lays out.
- **Removing the selected last page selects the new last page.** A resize
  keeps the current page.
- **No insets are added.** The pager ignores safe area and keyboard; each
  page handles its own.
- **Drive indicators from one place.** `onPageScroll` already reports settles
  as well as drags. Use it as the only writer of progress rather than also
  setting progress from `onPageSelected`.

## Examples

### Move with buttons

```tsx
import { useRef, useState } from 'react'
import { type PagerRef } from 'one'
import * as UI from 'one/ui'

function Onboarding({ onDone }: { onDone: () => void }) {
  const pager = useRef<PagerRef>(null)
  const [page, setPage] = useState(0)
  const last = 2

  return (
    <div style={{ flex: 1 }}>
      <UI.Pager
        ref={pager}
        style={{ flex: 1 }}
        onPageSelected={({ nativeEvent }) => setPage(nativeEvent.position)}
      >
        <div key="welcome"><span>Welcome</span></div>
        <div key="sync"><span>Sync</span></div>
        <div key="done"><span>Done</span></div>
      </UI.Pager>
      <button type="button" onClick={() => (page === last ? onDone() : pager.current?.setPage(page + 1))}>{page === last ? 'Start' : 'Next'}</button>
    </div>
  )
}
```

`onPageSelected` fires once on mount and after every swipe or `setPage`, so
`page` is right whether the user swipes or taps.

### Animate page dots

This example uses the React Native compatibility layer and Reanimated. Install `react-native-reanimated` and `react-native-worklets` in your React Native app.

```tsx
import Animated, { useAnimatedStyle, useSharedValue, type SharedValue } from 'react-native-reanimated'
import * as UI from 'one/ui'

function Dot({ index, progress }: { index: number; progress: SharedValue<number> }) {
  const style = useAnimatedStyle(() => ({
    opacity: Math.max(0.3, 1 - Math.abs(progress.get() - index)),
  }))
  return <Animated.View style={[{ width: 8, height: 8, borderRadius: 4, backgroundColor: 'black' }, style]} />
}

function Gallery({ photos }: { photos: string[] }) {
  const progress = useSharedValue(0)
  return (
    <div>
      <UI.Pager
        style={{ height: 360 }}
        onPageScroll={({ nativeEvent }) => progress.set(nativeEvent.position + nativeEvent.offset)}
      >
        {photos.map((uri) => (
          <div key={uri}><UI.Image source={{ uri }} style={{ flex: 1 }} /></div>
        ))}
      </UI.Pager>
      <div style={{ flexDirection: 'row', gap: 6, justifyContent: 'center' }}>
        {photos.map((uri, index) => <Dot key={uri} index={index} progress={progress} />)}
      </div>
    </div>
  )
}
```

`position + offset` is a continuous page number, such as 1.4 between the
second and third pages. Writing it to a shared value updates the dots on the
UI thread without a React render per frame.

## Migrating from react-native-pager-view

Replace the default import and JSX with `UI.Pager`, and type the ref as
`PagerRef` from `one`. Props, events, and ref methods keep their names and
payloads.
