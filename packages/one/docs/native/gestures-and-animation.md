---
title: "Gestures and Animation"
description: "Drive 60 and 120 fps motion and continuous gestures across web and native with one/values, one/gestures, and SwiftUI gestures."
---

`one` ships reactive animation values (`one/values`) and gesture recognizers (`one/gestures`), so you need no animation or gesture package. A value bound to an element's `motion` prop updates its style without a React render.

## Reactive values

Create a value with `useValue(initial)`, or `Values.value(initial)` outside React. Bind it to an element's `motion` prop so updates go straight to the renderer, and animate it with `Values.timing()` or `Values.spring()`:

```tsx fileName=components/FadeCard.tsx
import * as UI from 'one/ui'
import { Values, useValue } from 'one/values'

export function FadeCard() {
  const opacity = useValue(1)

  function toggle() {
    const next = opacity.get() > 0.5 ? 0.25 : 1
    opacity.setSource(Values.timing(next, { duration: 220 }))
  }

  return (
    <section style={{ display: 'flex', flexDirection: 'column', gap: 12 }}>
      <UI.Button onClick={toggle}>Toggle opacity</UI.Button>
      <div
        motion={{ opacity }}
        style={{ padding: 20, borderRadius: 12, backgroundColor: '#1d4ed8', color: '#ffffff' }}
      >
        Animated without React re-renders
      </div>
    </section>
  )
}
```

`Values.derive(() => ...)` computes a value from other values. `Values.batch(() => ...)` applies several updates in one frame. `useCurrent(value)` re-renders the component when a value changes; use it only when React output depends on the value.

## Continuous gestures

`one/gestures` has `tap`, `longPress`, `pan`, `pinch`, `rotation`, `fling`, `hover`, `native` and `custom` recognizers, combined with `simultaneous`, `exclusive` and `race`. Attach one with `useGesture(plan)` and write its outputs straight into values:

```tsx fileName=components/DraggableBox.tsx
import { Gestures, useGesture } from 'one/gestures'
import { Values, useValue } from 'one/values'

export function DraggableBox() {
  const x = useValue(0)
  const ref = useGesture(
    Gestures.pan({
      outputs: { translationX: x },
      onEnd: () => {
        x.setSource(Values.spring(0))
      },
    }),
  )

  return (
    <div
      ref={ref}
      style={{
        width: 72,
        height: 72,
        borderRadius: 16,
        backgroundColor: '#2563eb',
        touchAction: 'none',
      }}
      motion={{ translateX: x }}
    />
  )
}
```

Set `touchAction: 'none'` on horizontal or free-axis drag targets so browser touch scrolling does not compete with the pan. Keep every action a drag performs reachable from a button or the keyboard too.

## Scroll-linked values

Drive values from scroll position with `useScrollOffset` or the `scrollOffset` prop on `UI.Scroll` and `UI.VirtualList` (see [VirtualList, Scroll, List, and Swipeable](../ui-virtual-list.md)).

## SwiftUI gestures on `one/ios` views

`one/ios` views take SwiftUI gestures through `swiftStyle.gesture`, `highPriorityGesture` and `simultaneousGesture`. Each takes a `kind` (`drag`, `tap`, `spatialTap`, `longPress`, `magnify`, `rotate`), that gesture's options, and callbacks:

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

export function NativeSheetTrack({ onDetent }: { onDetent: (target: number) => void }) {
  const offset = useNativeState(0)

  return (
    <iOS.Rectangle
      style={{ height: 600 }}
      swiftStyle={{
        offset: { x: 0, y: offset },
        gesture: {
          kind: 'drag',
          bind: { state: offset, axis: 'y', range: [0, 500] },
          snap: {
            targets: [0, 250, 500],
            animation: { kind: 'spring', response: 0.35, dampingFraction: 0.8 },
          },
          onEnded: ({ snapTarget }) => {
            if (snapTarget !== undefined) onDetent(snapTarget)
          },
        },
      }}
    />
  )
}
```

- `bind` writes the `useNativeState` handle inside SwiftUI, so the view tracks the finger without a trip to JavaScript.
- `snap` animates to the nearest target on release and passes it to `onEnded` as `snapTarget`.
- To animate a state change from JavaScript, wrap it in `iOS.withAnimation('spring', () => offset.set(0))`.

## Platform differences

| Capability | iOS / macOS | Android / Linux | Web |
| --- | --- | --- | --- |
| `one/values` + `motion` | Native core frame updates | Native core frame updates | Direct DOM style updates |
| `one/gestures` | Native pointer & gesture core | Native pointer & gesture core | Pointer Events |
| `UI.Presence` | CSS exit transitions | CSS exit transitions | CSS exit transitions |
| `swiftStyle.gesture` + `useNativeState` | SwiftUI native gestures (iOS) | Unavailable | Unavailable |

## Related

- [Styling, reactive values, and gestures](../styling.md)
- [Tabs, Accordion, Presence, and Glass](../ui-disclosure.md)
- [App State, Keyboard, and Focus](app-state.md)
