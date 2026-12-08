---
title: Gradients
description: CSS gradients on every platform with backgroundImage, and SwiftUI gradient views on iOS
---

For a gradient that looks the same on iOS, Android, and web, write it as a
CSS string in the `backgroundImage` style of any element. One's native
renderer parses `linear-gradient()`, `radial-gradient()`,
`conic-gradient()` and their `repeating-` forms and draws them behind the
element's content; on web the string is plain CSS.

For gradients CSS cannot express, or inside a SwiftUI layout, iOS has five
views that draw SwiftUI's own gradients: `iOS.LinearGradient`,
`RadialGradient`, `EllipticalGradient`, `AngularGradient`, and
`MeshGradient`.

## Usage

```tsx
function Scrim() {
  return (
    <div
      style={{
        height: 120,
        backgroundImage: 'linear-gradient(to bottom, rgba(0,0,0,0.6), rgba(0,0,0,0))',
      }}
    />
  )
}
```

The gradient fills the element's box and sits under its children, like a
background color.

## How it works

**`backgroundImage`** strings are parsed and painted natively on iOS and
Android. On web the browser draws them.

**The SwiftUI views** each host the matching SwiftUI gradient
(`LinearGradient(gradient:startPoint:endPoint:)` and its siblings) and have
no size of their own: each fills the box its `style` gives it. Inside
another `one/ios` view, such as a `ZStack`, a gradient joins the parent's
SwiftUI tree instead of hosting itself.

The views check their props in JavaScript before anything reaches native
code. `LinearGradient` takes any color string; the other four take only
sRGB hex, `#RRGGBB` or `#RRGGBBAA`. Points and radii must be finite
numbers. A bad value throws at render with a message naming the prop.
Outside iOS, `one/ios` gradients throw that they need an iOS native build.

## API reference

Every SwiftUI gradient also takes `style`, `swiftStyle`, `testID`, `onLayout`,
and the accessibility label, hint, and value. Points are unit coordinates:
`{ x: 0, y: 0 }` is the top left corner and `{ x: 1, y: 1 }` the bottom right.

<PropsTable
  title="iOS.LinearGradient"
  source="generated/controlTypes.ts#LinearGradientProps"
  data={[
    {
      "name": "colors",
      "required": true,
      "type": "readonly string[]",
      "description": "Colors, from start to end. Any color string."
    },
    {
      "name": "locations",
      "type": "readonly number[]",
      "default": "[]",
      "description": "Stop positions from 0 to 1, one per color, in ascending order. Empty spaces the colors evenly."
    },
    {
      "name": "startPoint",
      "type": "Readonly<{ x: number; y: number }>",
      "default": "{ x: 0.5, y: 0 }",
      "description": "Where the first color sits."
    },
    {
      "name": "endPoint",
      "type": "Readonly<{ x: number; y: number }>",
      "default": "{ x: 0.5, y: 1 }",
      "description": "Where the last color sits."
    }
  ]}
/>

<PropsTable
  title="iOS.RadialGradient"
  source="generated/controlTypes.ts#RadialGradientProps"
  data={[
    {
      "name": "colors",
      "required": true,
      "type": "readonly string[]",
      "description": "Hex colors, from the center outward."
    },
    {
      "name": "center",
      "type": "Readonly<{ x: number; y: number }>",
      "default": "{ x: 0.5, y: 0.5 }",
      "description": "The center, in unit coordinates."
    },
    {
      "name": "startRadius",
      "type": "number",
      "default": "0",
      "description": "Where the first color starts, in points."
    },
    {
      "name": "endRadius",
      "required": true,
      "type": "number",
      "description": "Where the last color ends, in points."
    }
  ]}
/>

<PropsTable
  title="iOS.EllipticalGradient"
  source="generated/controlTypes.ts#EllipticalGradientProps"
  data={[
    {
      "name": "colors",
      "required": true,
      "type": "readonly string[]",
      "description": "Hex colors, from the center outward."
    },
    {
      "name": "center",
      "type": "Readonly<{ x: number; y: number }>",
      "default": "{ x: 0.5, y: 0.5 }",
      "description": "The center, in unit coordinates."
    },
    {
      "name": "startRadiusFraction",
      "type": "number",
      "default": "0",
      "description": "Where the first color starts, as a fraction of the box."
    },
    {
      "name": "endRadiusFraction",
      "type": "number",
      "default": "0.5",
      "description": "Where the last color ends, as a fraction of the box."
    }
  ]}
/>

<PropsTable
  title="iOS.AngularGradient"
  source="generated/controlTypes.ts#AngularGradientProps"
  data={[
    {
      "name": "colors",
      "required": true,
      "type": "readonly string[]",
      "description": "Hex colors, swept once around the center."
    },
    {
      "name": "center",
      "type": "Readonly<{ x: number; y: number }>",
      "default": "{ x: 0.5, y: 0.5 }",
      "description": "The center, in unit coordinates."
    },
    {
      "name": "angle",
      "type": "Readonly<{ radians: number }>",
      "default": "{ radians: 0 }",
      "description": "Rotates where the sweep begins."
    }
  ]}
/>

<PropsTable
  title="iOS.MeshGradient"
  source="generated/controlTypes.ts#MeshGradientProps"
  data={[
    {
      "name": "meshWidth",
      "required": true,
      "type": "number",
      "description": "Vertices per row, at least 2."
    },
    {
      "name": "meshHeight",
      "required": true,
      "type": "number",
      "description": "Rows of vertices, at least 2."
    },
    {
      "name": "points",
      "required": true,
      "type": "readonly Readonly<{ x: number; y: number }>[]",
      "description": "meshWidth × meshHeight vertex positions, row by row."
    },
    {
      "name": "colors",
      "required": true,
      "type": "readonly string[]",
      "description": "One hex color per vertex, in the same order."
    },
    {
      "name": "background",
      "type": "string",
      "default": "\"#00000000\"",
      "description": "Fills the box outside the mesh."
    },
    {
      "name": "smoothsColors",
      "type": "boolean",
      "default": "true",
      "description": "Blend with curves rather than straight lines."
    },
    {
      "name": "colorSpace",
      "type": "\"device\" | \"perceptual\"",
      "default": "\"device\"",
      "description": "The color space for blending."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| CSS string | Native renderer | Native renderer | Browser CSS |
| SwiftUI gradients | Yes | Throws | Throws |
| Mesh gradient | iOS 18 and later | Throws | Throws |

## Limits and gotchas

- **SwiftUI gradients need a size.** They have no content to measure, so give
  `style` a width and height, or flex, or the view is zero sized.
- **Most SwiftUI gradients take hex only.** `RadialGradient`,
  `EllipticalGradient`, `AngularGradient` and `MeshGradient` reject named
  colors, `rgb()` and theme colors. `LinearGradient` and `backgroundImage`
  strings take any color.
- **Unlabeled gradients are hidden from VoiceOver.** They count as decoration.
  Set `accessibilityLabel` when the colors carry meaning.
- **Only `LinearGradient` places stops.** The other SwiftUI gradients space
  their colors evenly. Repeat a color to hold it longer, or use a CSS string
  with explicit stop positions.
- **The same colors can blend differently.** SwiftUI and the CSS renderer
  interpolate in their own ways, so a SwiftUI gradient and a CSS gradient
  with the same stops need not match pixel for pixel.

## Examples

### Fade text out at the bottom of a card

```tsx examples/native/Preview.tsx
export function Preview({ body }: { body: string }) {
  return (
    <div style={{ position: 'relative', height: 160, overflow: 'hidden' }}>
      <span>{body}</span>
      <div
        style={{
          pointerEvents: 'none',
          position: 'absolute',
          left: 0,
          right: 0,
          bottom: 0,
          height: 48,
          backgroundImage: 'linear-gradient(to bottom, rgba(255,255,255,0), #ffffff)',
        }}
      />
    </div>
  )
}
```

The overlay sits on top of the text and fades to the card color.
`pointerEvents: 'none'` keeps it from catching taps meant for the text.

### Draw a progress ring on iOS

```tsx examples/native/ActivityRing.tsx
import { One } from 'one'
import { iOS } from 'one/ios'

export function Ring() {
  if (One.platform !== 'ios') return <div style={{ width: 120, height: 120 }} />
  return (
    <div style={{ width: 120, height: 120, borderRadius: 60, overflow: 'hidden' }}>
      <iOS.AngularGradient
        colors={['#34C759', '#30B0C7', '#34C759']}
        angle={{ radians: -Math.PI / 2 }}
        accessibilityLabel="Activity ring"
        style={{ flex: 1 }}
      />
    </div>
  )
}
```

Repeating the first color at the end closes the sweep without a seam. The
angle starts it at twelve o'clock, and the rounded parent clips it to a
circle.

### Paint a mesh background on iOS 18

```tsx examples/native/Aurora.tsx
import { iOS } from 'one/ios'

// three rows of three vertices, top to bottom
const points = [
  { x: 0, y: 0 }, { x: 0.5, y: 0 }, { x: 1, y: 0 },
  { x: 0, y: 0.5 }, { x: 0.6, y: 0.4 }, { x: 1, y: 0.5 },
  { x: 0, y: 1 }, { x: 0.5, y: 1 }, { x: 1, y: 1 },
]
const colors = [
  '#1B1F3B', '#2E3A87', '#1B1F3B',
  '#5B2C83', '#29B6F6', '#2E3A87',
  '#1B1F3B', '#5B2C83', '#1B1F3B',
]

export function Aurora() {
  return (
    <iOS.MeshGradient
      meshWidth={3}
      meshHeight={3}
      points={points}
      colors={colors}
      style={{ flex: 1 }}
    />
  )
}
```

A 3 × 3 mesh needs nine points and nine colors. Moving the middle point off
center bends the blend toward it; the edge points stay on the border so the
mesh covers the whole box.
