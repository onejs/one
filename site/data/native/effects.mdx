---
title: Effects
description: Edge fades, backdrop blur, and masks that render natively on iOS and Android and with CSS on web
---

Three visual effects under `one/ui`, each drawn by the platform's own
graphics stack:

| Effect | Purpose |
| --- | --- |
| `EdgeFade` | Fades content out toward one or more edges, as a list dissolves under a header. Fades to transparent or paints a color over the edge. |
| `Blur` | Blurs whatever is behind it, like a frosted toolbar. Its own children stay sharp. |
| `Mask` | Shows its children only where another element is opaque. Use it for gradient text or shaped images. |

## Usage

```tsx
import * as UI from 'one/ui'

function Feed() {
  return (
    <UI.EdgeFade top={48} bottom={64} style={{ flex: 1 }}>
      <Posts />
    </UI.EdgeFade>
  )
}
```

Both edges fade to transparent along the default `smooth` curve, so whatever
is behind the feed shows through.

## How it works

**EdgeFade** has two modes. `mask` fades the content's alpha; `overlay`
paints a color gradient over it. Without `mode`, it is `overlay` when any
edge has a color and `mask` otherwise.

- **Mask mode** on iOS draws a grayscale gradient into a mask layer on the
  view. On Android the view draws its children into a layer and applies
  each edge's alpha gradient to it.
- **Overlay mode** paints each edge's color above the children. On iOS the
  edge layer draws color strips as a sublayer instead of masking; on
  Android the view paints them after its children. A platform color, whose
  channels can't be read, paints black.

**Over a scroll view**, an EdgeFade whose child scrolls fades an edge only
while content is hidden past it. The fade deepens up to the edge's size as
content scrolls under it, and thins again as the content's end reaches
that edge. Content that fits shows no fade, and a list resting at its
start shows none at its start. Over anything that is not a scroll view,
the edges always fade. Edges across the scroll axis don't fade. No
JavaScript runs while it scrolls: on web, CSS scroll-driven animations set
each edge's depth; on iOS the edge layer observes the scroll view's bounds
and content size and redraws only the edges whose depth changed; on
Android the view redraws its edges on each native scroll change.

Presets reach native code by name and use cached gradients; a bezier or
stop list is sampled in JavaScript and sent as alpha values. On web both
modes are plain elements with CSS gradients.

**Blur** on iOS is a `UIVisualEffectView` with the chosen material. UIKit has
no blur intensity, so the view holds a paused animator at the intensity
and rebuilds it when UIKit may have reset it: on return from the background
and when the view enters a window. On Android 12 and later it records what
is drawn behind the view, blurs that recording with a Gaussian
`RenderEffect`, and draws a tint over it; children draw on top, sharp. On
web it is a CSS `backdrop-filter` blur of up to 20 pixels under a tinted
veil.

**Mask** mounts `maskElement` as an invisible first child. On iOS its layer
becomes the view's layer mask, which Core Animation renders live. On Android
the mask subtree is drawn into a reused bitmap, redrawn only when it changes,
and applied as an alpha mask. On web the mask subtree is serialized with its
computed styles into an SVG image used as a CSS `mask-image`.

## API reference

<PropsTable
  title="UI.Blur"
  source="effects/types.ts#BlurProps"
  data={[
    {
      "name": "intensity",
      "type": "number",
      "default": "50",
      "description": "Blur strength from 0 to 100. Values outside that range are clamped."
    },
    {
      "name": "tint",
      "type": "BlurTint",
      "default": "\"default\"",
      "description": "Native material name. Web approximates its tint with a frost veil."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Container layout and styling. Give the effect explicit bounds."
    }
  ]}
/>

`BlurTint` is `light`, `dark`, `default`, `extraLight`, `regular`,
`prominent`, or one of the system materials `systemUltraThinMaterial`,
`systemThinMaterial`, `systemMaterial`, `systemThickMaterial`, and
`systemChromeMaterial`, each also with a `Light` or `Dark` suffix.

<PropsTable
  title="UI.EdgeFade"
  source="effects/types.ts#EdgeFadeProps"
  data={[
    {
      "name": "top",
      "type": "boolean | number | EdgeConfig",
      "description": "Fade at the top edge."
    },
    {
      "name": "bottom",
      "type": "boolean | number | EdgeConfig",
      "description": "Fade at the bottom edge."
    },
    {
      "name": "left",
      "type": "boolean | number | EdgeConfig",
      "description": "Fade at the left edge."
    },
    {
      "name": "right",
      "type": "boolean | number | EdgeConfig",
      "description": "Fade at the right edge."
    },
    {
      "name": "start",
      "type": "boolean | number | EdgeConfig",
      "description": "Leading edge for the current layout direction. Overrides its physical edge."
    },
    {
      "name": "end",
      "type": "boolean | number | EdgeConfig",
      "description": "Trailing edge for the current layout direction. Overrides its physical edge."
    },
    {
      "name": "size",
      "type": "number",
      "default": "80",
      "description": "Default enabled-edge depth in dp."
    },
    {
      "name": "curve",
      "type": "EdgeFadeCurve",
      "default": "\"smooth\"",
      "description": "Default alpha curve."
    },
    {
      "name": "mode",
      "type": "EdgeFadeMode",
      "description": "mask fades alpha; overlay paints color. Defaults to overlay when any edge has a color, otherwise mask."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "Overlay color. Ignored in mask mode."
    },
    {
      "name": "radius",
      "type": "number",
      "description": "Corner radius shared by the fade and clipping. Use this instead of style.borderRadius."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Container layout and styling; borderRadius is ignored with a development warning."
    }
  ]}
/>

An edge takes `true` to use `size`, a number for its own depth, or an
`EdgeConfig`. `start` and `end` follow the layout direction and win over
`left` and `right`.

<PropsTable
  title="EdgeConfig"
  source="effects/types.ts#EdgeConfig"
  data={[
    {
      "name": "size",
      "type": "number",
      "description": "Override the component fade depth for this edge."
    },
    {
      "name": "curve",
      "type": "EdgeFadeCurve",
      "description": "Override the component curve for this edge."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "Override the overlay color for this edge. Ignored in mask mode."
    }
  ]}
/>

An `EdgeFadeCurve` is a preset (`smooth`, `smoother`, `sharp`, `gentle`,
`soft`, `linear`), a cubic bezier, or a list of alpha stops from the inner
edge to the outer edge.

<PropsTable
  title="CubicBezierCurve"
  source="effects/types.ts#CubicBezierCurve"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "\"cubicBezier\"",
      "description": "Select the cubic bezier curve."
    },
    {
      "name": "x1",
      "required": true,
      "type": "number",
      "description": "First control point x coordinate."
    },
    {
      "name": "y1",
      "required": true,
      "type": "number",
      "description": "First control point y coordinate."
    },
    {
      "name": "x2",
      "required": true,
      "type": "number",
      "description": "Second control point x coordinate."
    },
    {
      "name": "y2",
      "required": true,
      "type": "number",
      "description": "Second control point y coordinate."
    }
  ]}
/>

<PropsTable
  title="StopsCurve"
  source="effects/types.ts#StopsCurve"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "\"stops\"",
      "description": "Select an alpha-stop list."
    },
    {
      "name": "values",
      "required": true,
      "type": "[number, number, ...number[]]",
      "description": "At least two alpha values, ordered from the inner edge to the outer edge."
    }
  ]}
/>

<PropsTable
  title="UI.Mask"
  source="effects/types.ts#MaskProps"
  data={[
    {
      "name": "maskElement",
      "type": "ReactNode",
      "description": "The offscreen mask element. Opaque pixels show children; transparent pixels hide them."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Container layout and styling."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Blur | UIKit material | `RenderEffect` on Android 12+; tint only before | CSS backdrop filter |
| Mask | Live layer mask | Bitmap, redrawn on change | CSS mask image |

## Limits and gotchas

- **Use `radius`, not `borderRadius`, on EdgeFade.** The fade and the clip
  share `radius`; `style.borderRadius` is ignored, with a warning in
  development.
- **Blur needs bounds.** The blur fills the view behind its children, so give
  it a size or absolute position.
- **Android 11 and earlier get no blur.** `Blur` draws only its tint.
- **The mask must cover the content.** It is laid out to fill the view;
  anything outside the opaque parts of the mask is hidden. A `maskElement`
  that is not an element warns once and renders the children unmasked.

## Examples

### Frosted header over a scrolling list

```tsx
import * as UI from 'one/ui'

function Screen() {
  return (
    <div style={{ flex: 1 }}>
      <UI.Scroll contentInset={{ top: 96 }}>
        <Posts />
      </UI.Scroll>
      <UI.Blur
        tint="systemChromeMaterial"
        style={{ position: 'absolute', top: 0, left: 0, right: 0, height: 96, justifyContent: 'flex-end', padding: 16 }}
      >
        <span style={{ fontSize: 28, fontWeight: '700' }}>Feed</span>
      </UI.Blur>
    </div>
  )
}
```

The list scrolls under the header and shows through it blurred; the title
stays sharp. The top content inset keeps the first post clear of the
header at rest.

### Fade a horizontal list into the background color

```tsx
import * as UI from 'one/ui'

function Chips() {
  return (
    <UI.EdgeFade end={{ size: 32, color: '#ffffff' }} style={{ height: 44 }}>
      <UI.Scroll axis="x" showsHorizontalScrollIndicator={false}>
        <ChipRow />
      </UI.Scroll>
    </UI.EdgeFade>
  )
}
```

The color selects overlay mode, which paints white over the trailing edge.
`end` is the left side in right-to-left layouts. The fade shows only while
chips are hidden past that edge.

### Gradient text

```tsx
import * as UI from 'one/ui'

function Title() {
  return (
    <UI.Mask maskElement={<span style={{ fontSize: 40, fontWeight: '800' }}>One</span>}>
      <div style={{ height: 48, width: 120, backgroundImage: 'linear-gradient(to right, #ff5f6d, #ffc371)' }} />
    </UI.Mask>
  )
}
```

The text is the mask, so the gradient view shows only inside the letters.

## Credit

The ordinary iOS blur is adapted from
[react-native-blur](https://github.com/sbaiahmed1/react-native-blur) by Ahmed
Sbai. The EdgeFade native fades are adapted from
[react-native-edge-fade](https://github.com/AmatoGiulio/react-native-edge-fade)
by Giulio Amato.
