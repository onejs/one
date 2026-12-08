---
title: iOS Progress and Gauges
description: SwiftUI ProgressView and Gauge under one/ios
---

<NativeHero
  src="/native/ios-progress.webp"
  alt="one/ios ProgressView and Gauge in linear and circular styles"
/>

`ProgressView` and `Gauge` are SwiftUI's own views. `ProgressView` shows a
determinate bar or an indeterminate spinner; use it for work with a known
or unknown total. `Gauge` shows a value within fixed bounds, such as a
speed, with optional labels. Both take plain numbers and throw at render
when one is out of range. They are iOS only.

## Usage

```tsx
import { iOS } from 'one/ios'

function Download({ downloaded, size }: { downloaded: number; size: number }) {
  return (
    <>
      <iOS.ProgressView label="Download" value={downloaded} total={size} />
      <iOS.ProgressView label="Loading" />
    </>
  )
}
```

A set `value` draws a determinate bar; an unset one draws a spinner.

Both also accept `accessibilityLabel`, `accessibilityHint`,
`accessibilityValue`, `testID`, `style`, `onLayout`, and `swiftStyle`.

## How it works

Both views take plain props, not controlled values: the user cannot edit
them, so there is no revision or change callback. The numbers are
validated before they reach native code. `progressViewStyle` and
`gaugeStyle` are SwiftUI modifiers set through `swiftStyle`, and their
names are checked against the device's iOS version.

## ProgressView

`ProgressView` shows determinate progress when `value` is set and a spinner
when it is not. `value` must be finite and lie between 0 and `total`, and
`total` must be finite and above zero, or the view throws.

```tsx
import { iOS } from 'one/ios'

function Sync({ done, total }: { done: number; total: number }) {
  return (
    <iOS.ProgressView
      label="Sync"
      value={done}
      total={total}
      swiftStyle={{ progressViewStyle: 'linear' }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ProgressViewProps"
  data={[
    {
      "name": "value",
      "type": "number",
      "description": "Work done. Leave it unset for a spinner."
    },
    {
      "name": "total",
      "type": "number",
      "default": "1",
      "description": "Work in all. Must be above zero."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "Text shown with the bar."
    }
  ]}
/>

`progressViewStyle` and `disabled` are SwiftUI modifiers set through
`swiftStyle`. `progressViewStyle` is `automatic`, `linear`, or `circular`.

## Gauge

`Gauge` shows `value` within `in`. Every number must be finite, the lower
bound must be below the upper bound, and the value must lie within the
range, or the gauge throws.

```tsx
import { iOS } from 'one/ios'

function Speed({ speed }: { speed: number }) {
  return (
    <iOS.Gauge
      label="Speed"
      value={speed}
      in={[0, 120]}
      currentValueLabel={`${speed}`}
      swiftStyle={{ gaugeStyle: 'accessoryCircular' }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#GaugeProps"
  data={[
    {
      "name": "value",
      "type": "number",
      "default": "0",
      "description": "The current value."
    },
    {
      "name": "in",
      "type": "readonly [number, number]",
      "default": "[0, 1]",
      "description": "The allowed range as [lower, upper]."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "What the gauge measures."
    },
    {
      "name": "currentValueLabel",
      "type": "string",
      "default": "\"\"",
      "description": "Text for the current value."
    },
    {
      "name": "minimumValueLabel",
      "type": "string",
      "default": "\"\"",
      "description": "Text at the low end."
    },
    {
      "name": "maximumValueLabel",
      "type": "string",
      "default": "\"\"",
      "description": "Text at the high end."
    }
  ]}
/>

`gaugeStyle` and `disabled` are SwiftUI modifiers set through `swiftStyle`.
`gaugeStyle` is `automatic`, `linearCapacity`, `accessoryLinear`,
`accessoryLinearCapacity`, `accessoryCircular`, or `accessoryCircularCapacity`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI views | Throws | Throws |
| Styles | Native styles | None | None |

## Limits and gotchas

- **Ranges are checked at render.** A value outside its bounds, a total at or
  below zero, or an inverted gauge range throws.
- **Progress is one way.** These views take numbers and report nothing back;
  there is no change callback or revision.
