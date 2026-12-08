---
title: iOS Animators
description: SwiftUI PhaseAnimator and KeyframeAnimator under one/ios, run natively
---

`iOS.PhaseAnimator` and `iOS.KeyframeAnimator` are SwiftUI's
`PhaseAnimator` and `KeyframeAnimator`. SwiftUI runs the timing,
interpolation, springs, and interruption on the main thread; JavaScript
drives no frames. The content closure is the `children` function, which
returns `one/ios` views like any other container.

Use `PhaseAnimator` to cycle or step through discrete phases, and
`KeyframeAnimator` for a timeline over a number or a record of numbers.
Only `swiftStyle` may change with the phase or value: every other prop,
the element types, and the children must come out the same. Both are iOS
only.

## Usage

```tsx
import { iOS } from 'one/ios'

function Liked({ likes }: { likes: number }) {
  return (
    <iOS.PhaseAnimator
      phases={[0, 1, 2]}
      trigger={likes}
      animation={(phase) => (phase === 1 ? 'bouncy' : 'easeInOut')}
    >
      {(phase) => (
        <iOS.Image
          systemName="heart.fill"
          swiftStyle={{ scaleEffectWithSAndAnchor: { s: phase === 1 ? 1.4 : 1, anchor: 'center' } }}
        />
      )}
    </iOS.PhaseAnimator>
  )
}
```

Each change of `likes` runs every phase once. The heart scales up on phase 1
and settles back, with the animation into each phase picked by the
`animation` function.

## How it works

The content closure never runs per frame. It runs during render: once per
phase for `PhaseAnimator`, and for `KeyframeAnimator` at the initial value
plus one unit step per field. The results must agree on everything except
`swiftStyle`; each style that differs becomes an animated style carrying
every result, and SwiftUI computes each frame's numbers from them.

For keyframes, each `swiftStyle` number must follow the value linearly,
such as `value.scale` or `40 * value.width + 8`. An extra sample checks
this at render: a closure whose numbers curve with the value, or whose
strings or colors change with it, throws. The `keyframes` function must
not read its argument.

## PhaseAnimator

`PhaseAnimator(_:trigger:content:animation:)` without a trigger cycles through
`phases` while it is on screen. With `trigger`, each change, compared with
`Object.is`, runs every phase once and returns to the first.

```tsx
import { iOS } from 'one/ios'

function LikedBadge({ likes }: { likes: number }) {
  return (
    <iOS.PhaseAnimator
      phases={[0, 1, 2]}
      trigger={likes}
      animation={(phase) => (phase === 1 ? 'bouncy' : 'easeInOut')}
    >
      {(phase) => (
        <iOS.Image
          systemName="heart.fill"
          swiftStyle={{ scaleEffectWithSAndAnchor: { s: phase === 1 ? 1.4 : 1, anchor: 'center' } }}
        />
      )}
    </iOS.PhaseAnimator>
  )
}
```

The closure runs once per phase during render, and SwiftUI animates from one
phase's `swiftStyle` to the next. Colors that change by phase must be plain
colors; a platform color throws. `animation` returns one of the named
animations: `default`, `interpolatingSpring`, `spring`, `interactiveSpring`,
`smooth`, `snappy`, `bouncy`, `easeInOut`, `easeIn`, `easeOut`, or `linear`,
or a configured value such as `{ kind: 'easeOut', duration: 0.5 }` or
`{ kind: 'spring', response: 0.35, dampingFraction: 0.8 }`. Use null to change
without animation. Durations are in seconds. Unset, every phase uses `default`.

<PropsTable
  title="Props"
  source="animatorTypes.ts#PhaseAnimatorProps"
  data={[
    {
      "name": "phases",
      "required": true,
      "type": "Iterable<Phase>",
      "description": "The phases, in order. Must not be empty."
    },
    {
      "name": "trigger",
      "type": "unknown",
      "description": "Runs the phases once each time it changes. Omit it to cycle."
    },
    {
      "name": "animation",
      "type": "(phase: Phase) => SDKAnimationValue | null",
      "default": "'default'",
      "description": "A named or configured SDK animation into a phase, or null to change without one."
    },
    {
      "name": "children",
      "required": true,
      "type": "(phase: Phase) => ReactNode",
      "description": "The content closure."
    }
  ]}
/>

## KeyframeAnimator

`KeyframeAnimator(initialValue:repeating:content:keyframes:)` and
`KeyframeAnimator(initialValue:trigger:content:keyframes:)`. The value is a
number or a record of up to eight numbers. With `repeating`, the default
without a trigger, the timeline loops; with `trigger` it plays once per
change. Passing both throws.

```tsx
import { iOS } from 'one/ios'

function Done({ count }: { count: number }) {
  return (
    <iOS.KeyframeAnimator
      initialValue={{ scale: 1, lift: 0 }}
      trigger={count}
      keyframes={() => [
        iOS.KeyframeTrack('scale', [
          iOS.LinearKeyframe(1.2, { duration: 0.2 }),
          iOS.SpringKeyframe(1, { spring: 'bouncy' }),
        ]),
        iOS.KeyframeTrack('lift', [
          iOS.CubicKeyframe(-30, { duration: 0.3 }),
          iOS.MoveKeyframe(0),
        ]),
      ]}
    >
      {(value) => (
        <iOS.Text
          text="Done"
          swiftStyle={{ scaleEffectWithSAndAnchor: { s: value.scale, anchor: 'center' }, offset: { x: 0, y: value.lift } }}
        />
      )}
    </iOS.KeyframeAnimator>
  )
}
```

<PropsTable
  title="Props"
  source="animatorTypes.ts#KeyframeAnimatorProps"
  data={[
    {
      "name": "initialValue",
      "required": true,
      "type": "Value",
      "description": "A number, or a record of up to eight numbers."
    },
    {
      "name": "repeating",
      "type": "boolean",
      "default": "true",
      "description": "Loops the timeline. Not allowed with trigger."
    },
    {
      "name": "trigger",
      "type": "unknown",
      "description": "Plays the timeline once each time it changes."
    },
    {
      "name": "keyframes",
      "required": true,
      "type": "(value: Value) => readonly KeyframeTrack<Value>[] | readonly Keyframe<Value>[]",
      "description": "Tracks, or keyframes for the whole value."
    },
    {
      "name": "children",
      "required": true,
      "type": "(value: Value) => ReactNode",
      "description": "The content closure."
    }
  ]}
/>

`KeyframeTrack(keyPath, keyframes)` animates one field;
`KeyframeTrack(keyframes)` or a bare list of keyframes animates the whole
value. A field takes one track, and tracks and bare keyframes must not mix.
Durations must be finite and nonnegative; velocities, curves, and springs are
checked at render.

| Keyframe | SwiftUI | Options |
| --- | --- | --- |
| `LinearKeyframe` | Linear | duration, timingCurve |
| `SpringKeyframe` | Spring | duration, spring, startVelocity |
| `CubicKeyframe` | Cubic | duration, startVelocity, endVelocity |
| `MoveKeyframe` | Move | none |

`timingCurve` is a `UnitCurve` name, `linear`, `easeIn`, `easeOut`,
`easeInOut`, `circularEaseIn`, `circularEaseOut`, or `circularEaseInOut`, or a
bezier `{ startControlPoint, endControlPoint }`. `spring` is `smooth`,
`snappy`, `bouncy`, or a `Spring` initializer: `{ duration, bounce }`,
`{ mass, stiffness, damping }`, `{ response, dampingRatio }`, or
`{ settlingDuration, dampingRatio }`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI timing | Throws | Throws |
| Frames | Main thread | None | None |

## Limits and gotchas

- **Only swiftStyle varies.** Props other than `swiftStyle`, element types,
  and children must come out the same for every phase or value.
- **Keyframe numbers are linear.** Each style number must follow the value
  linearly; strings and colors must not change with it, and the same
  modifiers must apply at every value.
- **Tracks are strict.** At most eight fields, one track per field, no mixing
  tracks with bare keyframes, and the `keyframes` function must not read its
  argument.
- **Phase colors must be plain.** A platform color that changes by phase
  throws.
