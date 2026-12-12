---
title: "Styling"
description: "Style apps with portable CSS, animate with reactive values, and respond to gestures on every target."
---

Write CSS property names in camel case in JSX. Shared styles use the portable CSS subset: leave browser-only properties such as `cursor` out of shared styles and stylesheets, and put pointer and hover rules in `*.web.css` or `*.web.tsx`. Use CSS custom properties for values a subtree inherits. A theme can set `color-scheme: light dark` and pick colors with `light-dark()`. CSS imports and class names work on web and native; `native.css: false` in `one.config.ts` turns native stylesheet processing off. See the [styling reference](styling-reference.md) for every property, keyword and selector native supports.

Native text without a `font-family` uses the platform's system font, as `system-ui` does. A browser starts in serif, so set `system-ui` or the app's font on a root element in a shared style or stylesheet to match on the web; a `*.web.css` rule reaches only the web.

On iOS, WebKit's text style keywords set the system font at the user's Dynamic Type size: `font: '-apple-system-body'`, and likewise `-apple-system-headline`, `-subheadline`, `-footnote`, `-caption1`, `-caption2`, `-title1`, `-title2`, and `-title3`. Text restyles when the user changes their text size. On macOS the same keywords resolve to AppKit text styles, as in Safari on Mac, resetting `line-height` to `normal`. Android and Linux drop the declaration, matching Chrome.

Use inline `style` for one-off declarations and `style()` for reusable atomic classes, spreading its result onto the element. When two pieces set the same property under the same condition, the later one wins.

```tsx fileName=components/Status.tsx
import { style } from 'one'

const badge = style({ padding: 12, borderRadius: 6 })
const compact = style({ padding: 6 })

export function Status() {
  return <span {...style(badge, compact)}>Ready</span>
}
```

An app with a PostCSS configuration installs `postcss` and its plugins as dependencies. For Tailwind v4, add `@tailwindcss/postcss` to the configuration. The native host implements a subset of the browser cascade, so check the generated CSS before sharing utilities with native routes.

## View transitions on iOS

Wrap a state or route change in `document.startViewTransition(update)` or `document.startViewTransition({ update, types })`. Give the source and destination the same CSS `view-transition-name`, including elements mounted through a portal, and use each name once per state.

Within a window or across a native stack push or pop, One animates the bounds and crossfades the contents of each matching named element. Return the promise from a router push so capture waits for the destination route. For UIKit's single-source zoom transition, use `One.Zoom.Source` with `<Link zoom>` or `router.push(href, { zoom })`.

The returned transition exposes `updateCallbackDone`, `ready`, `finished`, and `skipTransition()`. Native iOS omits styling for the `::view-transition-*` pseudo-elements.

## Text selection

One defaults to `user-select: none` for buttons, select controls, disclosure summaries, and non-text controls such as checkboxes, radio buttons, and range inputs. The same default applies to interactive one/ui parts such as buttons, tab triggers, menu items, switches, accordion triggers, and slider controls.

Prose, links, code and editable fields stay selectable. To make a control's text selectable, set `userSelect: 'text'` in `style` or `style()`, or `user-select: text` in CSS.

## Reactive values

`useValue(initial)` creates a value that survives renders; read it with `get()` and change it with `set()`. Bind a numeric value through the `motion` prop and the renderer updates that style directly, without a React render. Its transform keys take plain numbers: `translateX` and friends in points, `scale` as a factor, and `rotate`, `rotateX`, `rotateY` and `rotateZ` in radians, where a `transform` string takes `deg`. Use `useCurrent(value)` when React output depends on the value. Outside a component, create one with `Values.value(initial)`. One also exposes built-in reactive signals from `one`: [`useRouteValues()`](hooks-useRouteValues.md), [`useWindowValues()`](hooks-useWindowValues.md), [`useKeyboardValues()`](native/app-state.md#onekeyboard-and-usekeyboardvalues), and [`useScrollOffset()`](native/app-state.md#viewport-motion-and-appearance-hooks).

```tsx fileName=components/Fade.tsx
import { useValue } from 'one/values'

export function Fade() {
  const opacity = useValue(1)

  return (
    <section>
      <button type="button" onClick={() => opacity.set(0.5)}>
        Dim preview
      </button>
      <p motion={{ opacity }}>Preview</p>
    </section>
  )
}
```

`Values.timing()` and `Values.spring()` create motion sources. Pass one to `value.setSource()` to animate toward a target. `Values.timeline(keyframes, { iterations, direction })` plays keyframes with the options a CSS animation takes; `{ iterations: Infinity }` repeats until another source, `set()` or `stopAnimation()` replaces it.

```tsx
pulse.setSource(
  Values.timeline(
    [
      { at: 0, value: 1 },
      { at: 600, value: 0.4 },
    ],
    { iterations: Infinity, direction: 'alternate' },
  ),
)
```

In a component, derive values with the hooks from `one` so they keep their identity across renders. A bound style follows its value's identity, so a value created during render re-attaches every render. `useInterpolate(input, inputRange, outputRange, options)` maps a value through ranges, and so do `Values.add`, `multiply` and the other operators inside `useMemo`; both run in the renderer without calling back into JavaScript. `useDerive(compute, deps)` runs JavaScript when an input changes. `useDeriveFields(compute, deps)` returns one value per field of the computed object, for a single computation that drives several styles. `one check` warns when a component body creates a value directly.

```tsx components/Reveal.tsx
import { Values, useDeriveFields, useInterpolate, useValue } from 'one/values'

export function Reveal() {
  const progress = useValue(0)
  const opacity = useInterpolate(progress, [0, 0.4], [0, 1], { right: 'clamp' })
  const frame = useDeriveFields(
    () => ({ y: (1 - progress.get()) * 24, scale: 0.96 + progress.get() * 0.04 }),
    [progress],
  )

  return (
    <section>
      <button type="button" onClick={() => progress.setSource(Values.spring(1))}>
        Show details
      </button>
      <p motion={{ opacity, translateY: frame.y, scale: frame.scale }}>Details</p>
    </section>
  )
}
```

## Gestures

`useGesture(plan)` returns a ref for the element that receives the gesture. Build the plan from recognizers such as `pan`, `tap` and `pinch`, which can write samples straight into values.

```tsx fileName=components/DragPreview.tsx
import { Gestures, useGesture } from 'one/gestures'
import { useValue } from 'one/values'

export function DragPreview() {
  const x = useValue(0)
  const ref = useGesture(
    Gestures.pan({ outputs: { translationX: x } }),
  )

  return (
    <div ref={ref} style={{ touchAction: 'none' }} motion={{ translateX: x }}>
      Drag preview
    </div>
  )
}
```

A pan measures `translation` from the press. The first `onChange` can already report a large distance if the pointer moved far before the first sample. Add the translation to the position at press time.

Use gestures for continuous input such as dragging and pinching. Keep actions on buttons and links, which keyboards and assistive technology can reach, and give any gesture-only action an equivalent control.
