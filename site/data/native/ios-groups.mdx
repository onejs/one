---
title: iOS Groups
description: SwiftUI Group, GroupBox, disclosure, glass, overlay, slot, and swipe views under one/ios
---

<NativeHero
  src="/native/ios-groups.webp"
  alt="one/ios GroupBox, DisclosureGroup, ControlGroup, and LabeledContent drawn by SwiftUI"
/>

`one/ios` grouping, disclosure, glass, and modifier slot views are SwiftUI's
own: `Group`, `GroupBox`, `ViewThatFits`, `GeometryReader`, `TimelineView`,
`Canvas`, `ControlGroup`, `DisclosureGroup`, `Divider`, `Link`,
`LabeledContent`, `GlassEffect`, `GlassEffectContainer`, `Overlay`,
`ViewSlot`, and `SwipeActions`. They group
related rows and controls, adapt to available space, and attach native content
such as overlays, insets, and swipe actions to a view.

Use `GroupBox` and `DisclosureGroup` for settings cards, `ControlGroup`
for segmented controls, `GlassEffect` for Liquid Glass surfaces on iOS 26
and later, and `ViewSlot` when a SwiftUI modifier slot needs native
content. They are iOS only.

## Usage

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

export function AdvancedSettings() {
  const [open, setOpen] = useState(false)
  const [debug, setDebug] = useState(false)

  return (
    <iOS.DisclosureGroup
      label="Advanced"
      isExpanded={open}
      onIsExpandedChange={setOpen}
    >
      <iOS.Toggle label="Debug" isOn={debug} onIsOnChange={setDebug} />
    </iOS.DisclosureGroup>
  )
}
```

The group expands natively and reports its height as content opens and closes,
so following siblings move with it. The expansion is controlled: the native
tap proposes, and the state update accepts.

## How it works

Group views compose into the parent's SwiftUI tree like any container,
measuring their SwiftUI content and reporting the height back. Controls inside
them stay interactive: taps in an overlay, a slot, or a swipe action reach
React handlers. `DisclosureGroup` is the only controlled one, with an
expansion flag, change callback, and revision like any controlled value.

Slots and markers follow strict rules checked in JavaScript. `Overlay` takes
at most one `Overlay.Content`, `ViewSlot` takes exactly one
`ViewSlot.Content`, and `SwipeActions` takes at most one `Actions` group per
edge. Unknown slot names and slots newer than the device iOS throw, as do
children that are not SwiftUI views.

## Group

`Group` groups children with no visual effect. Use it to apply modifiers or
structure to several views at once.

```tsx
import { iOS } from 'one/ios'

function Pair() {
  return (
    <iOS.Group>
      <iOS.Text text="First" />
      <iOS.Text text="Second" />
    </iOS.Group>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#GroupProps"
  data={[
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The grouped views."
    }
  ]}
/>

## GroupBox

`GroupBox` draws SwiftUI's standard group box around its native children.
`label` is optional; omit it for the unlabeled SwiftUI initializer. The box
measures its content and stretches to its parent's width.

```tsx
import { iOS } from 'one/ios'

function Account() {
  return (
    <iOS.GroupBox label="Account">
      <iOS.Text text="Signed in" />
    </iOS.GroupBox>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#GroupBoxProps"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The title. Omit it for an unlabeled box."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "The boxed content."
    }
  ]}
/>

## ViewThatFits

`ViewThatFits` shows SwiftUI's first child that fits the proposed size. It
needs iOS 16 or newer. Children stay in preference order; `axes` controls
which dimensions SwiftUI tests, and when none fits SwiftUI shows the last
child. Give the view a `style.height` when vertical fit should use a finite
height proposal: without it the container measures its chosen child and the
vertical proposal is unbounded.

```tsx
import { iOS } from 'one/ios'

function AdaptiveAction({ run }: { run: () => void }) {
  return (
    <iOS.ViewThatFits axes="horizontal">
      <iOS.Button label="Detailed action" onPress={run} />
      <iOS.Button label="Action" onPress={run} />
    </iOS.ViewThatFits>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#ViewThatFitsProps"
  data={[
    {
      "name": "axes",
      "type": "ViewThatFitsAxes",
      "default": "\"both\"",
      "description": "horizontal, vertical, or both: the dimensions tested for fit."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Candidates, most preferred first."
    }
  ]}
/>

## GeometryReader

`GeometryReader` adapts SwiftUI's content builder to a JavaScript function
receiving a `GeometryProxy`. The native reader mounts first; the builder runs
after SwiftUI reports real geometry and runs again when that geometry
changes. No placeholder geometry is delivered. Its returned content composes
natively. Give the reader an explicit size or `flex: 1`, because it fills the
box it is offered. A non-function child throws.

```tsx
import { iOS } from 'one/ios'

function Measured() {
  return (
    <iOS.GeometryReader style={{ height: 100 }}>
      {(geometry) => <iOS.Text text={`wide ${Math.round(geometry.size.width)}`} />}
    </iOS.GeometryReader>
  )
}
```

`size` and `safeAreaInsets` come from the native geometry proxy.
`frame('global')` and `frame('local')` adapt SwiftUI's `frame(in:)`; frames
and size are reported separately, so a transformed global frame does not
replace the reader's layout size. Named coordinate spaces throw instead of
returning an unrelated frame. A reader in a scroll view can update while
scrolling, so keep the builder cheap and observe it from an effect when
updating React state outside its native content.

<PropsTable
  title="Props"
  source="groupTypes.ts#GeometryReaderProps"
  data={[
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(geometry: GeometryProxy) => ReactNode",
      "description": "The content closure, run with the native geometry snapshot."
    }
  ]}
/>

<PropsTable
  title="GeometryProxy"
  source="groupTypes.ts#GeometryProxy"
  data={[
    {
      "name": "size",
      "type": "GeometryProxySize",
      "description": "The reader size: { width, height }."
    },
    {
      "name": "safeAreaInsets",
      "type": "GeometryProxySafeAreaInsets",
      "description": "The safe-area insets: { top, leading, bottom, trailing }."
    },
    {
      "name": "frame",
      "type": "(coordinateSpace: 'global' | 'local') => GeometryProxyFrame",
      "description": "SwiftUI frame(in:), using a global or local coordinate-space argument."
    }
  ]}
/>

## TimelineView

`TimelineView` re-runs its content as time passes. Native owns the schedule, so
SwiftUI decides when each entry is due; every entry's `date` and `cadence`
reach your function, which returns the content for that moment. Reach for it
for clocks, countdowns, and anything that should refresh on a clock instead of
on state. Nothing renders until the first entry, which arrives as the view
appears, and the view sizes to its content. A non-function child throws.

```tsx
import { iOS } from 'one/ios'

function Clock() {
  return (
    <iOS.TimelineView schedule="everyMinute">
      {({ date }) => (
        <iOS.Text text={date.toLocaleTimeString([], { timeStyle: 'short' })} />
      )}
    </iOS.TimelineView>
  )
}
```

`schedule` takes `'everyMinute'`, `{ type: 'periodic', from, by }` with `by` in
seconds, or `{ type: 'explicit', dates }`. These are SwiftUI's `.everyMinute`,
`.periodic(from:by:)` and `.explicit(_:)`. The animation schedule is not bound.
SwiftUI ends an explicit timeline at its last date, so the content runs for each
date but the last.
`cadence` is `'live'`, `'seconds'`, or `'minutes'`: how often SwiftUI expects to
refresh. SwiftUI lowers it when fast updates are not needed, so a clock can
leave out its seconds when the cadence is `'minutes'`.

<PropsTable
  title="Props"
  source="groupTypes.ts#TimelineViewProps"
  data={[
    {
      "name": "schedule",
      "required": true,
      "type": "TimelineSchedule",
      "description": "'everyMinute', { type: 'periodic', from: Date, by: number }, or { type: 'explicit', dates: Date[] }."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(context: TimelineViewContext) => ReactNode",
      "description": "The content closure, run with the date and cadence of each entry."
    }
  ]}
/>

<PropsTable
  title="TimelineViewContext"
  source="groupTypes.ts#TimelineViewContext"
  data={[
    {
      "name": "date",
      "type": "Date",
      "description": "The date of the entry the content is drawn for."
    },
    {
      "name": "cadence",
      "type": "TimelineCadence",
      "description": "How often SwiftUI expects to refresh the content: 'live', 'seconds', or 'minutes'."
    }
  ]}
/>

## Canvas

`Canvas` is SwiftUI's immediate-mode 2D drawing view. Its function child gets
`(context, size)` and draws with the same calls as SwiftUI's `GraphicsContext`:
`fill`, `stroke`, `draw`, `clip`, `translateBy`, `scaleBy`, `rotate`, `opacity`,
`blendMode`, and `drawLayer`. Reach for it for charts, gauges, sparklines and
anything custom that would be too many views. The canvas fills the box it is
given, as SwiftUI's does, so give it a height with `style`; inside a SwiftUI
container such as `TimelineView`, give it one with `swiftStyle={{ height }}`.

React runs your function and records each call; native then replays the calls on
the real `GraphicsContext`. Nothing is drawn until native has laid the canvas out
and reported its size, so the first frame is blank. The function runs again when
the size or the state it reads changes. Put a canvas in a `TimelineView` to
animate it.

```tsx
import { iOS } from 'one/ios'

const { Canvas, Path, Shading } = iOS

function Ring({ progress }: { progress: number }) {
  return (
    <Canvas style={{ height: 120 }}>
      {(context, size) => {
        const center = { x: size.width / 2, y: size.height / 2 }
        const arc = new Path()
        arc.addArc(center, 40, iOS.Angle.degrees(-90), iOS.Angle.degrees(-90 + 360 * progress), false)
        context.stroke(arc, Shading.color('#3E63DD'), { lineWidth: 8, lineCap: 'round' })
        context.draw({ text: `${Math.round(progress * 100)}%`, fontSize: 20, fontWeight: 'bold' }, { at: center })
      }}
    </Canvas>
  )
}
```

`Path` is a value builder that mirrors SwiftUI's `Path`: `move`, `addLine`,
`addQuadCurve`, `addCurve`, `addArc`, `addRect`, `addRoundedRect`, `addEllipse`,
and `closeSubpath`, with `Path.rect`, `Path.ellipse` and `Path.roundedRect` for
the common shapes. `Angle.degrees` and `Angle.radians` make angles. `Shading`
takes `color`, `linearGradient` and `radialGradient`, built from a `Gradient` of
colors or color stops. `draw` takes text `{ text, fontSize, fontWeight, color }`
or an SF Symbol `{ systemName, color }`, placed `{ at, anchor }` or `{ in }` a
rectangle. `stroke` takes a line width or `{ lineWidth, lineCap, lineJoin,
miterLimit, dash, dashPhase }`, and `fill` and `clip` take `{ eoFill,
antialiased }`.

Anything SwiftUI would reject throws: a path call that needs a current point
before there is one, a negative line width, an opacity outside 0 to 1, a
non-finite number, an unknown blend mode or a color that does not parse. Images
are not bound yet. Standalone `Shape` views are a separate view; `Path` is
shared with them.

<PropsTable
  title="Props"
  source="canvas.ts#CanvasProps"
  data={[
    {
      "name": "opaque",
      "type": "boolean",
      "default": "false",
      "description": "Tells SwiftUI the canvas draws every pixel, so it can skip blending."
    },
    {
      "name": "colorMode",
      "type": "CanvasColorMode",
      "default": "'nonLinear'",
      "description": "The color space the canvas draws in: 'nonLinear', 'linear', or 'extendedLinear'."
    },
    {
      "name": "rendersAsynchronously",
      "type": "boolean",
      "default": "false",
      "description": "Lets SwiftUI draw the canvas off the main thread."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "(context: GraphicsContext, size: CanvasSize) => void",
      "description": "The renderer, run with the context and the canvas size."
    }
  ]}
/>

## ControlGroup

`ControlGroup` groups controls into one segmented unit with an optional
`label` and `systemImage`. The style name is checked against the device's iOS
version.

```tsx
import { iOS } from 'one/ios'

function Zoom({ zoomIn, zoomOut }: { zoomIn: () => void; zoomOut: () => void }) {
  return (
    <iOS.ControlGroup label="Zoom" controlGroupStyle="palette">
      <iOS.Button label="In" onPress={zoomIn} />
      <iOS.Button label="Out" onPress={zoomOut} />
    </iOS.ControlGroup>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#ControlGroupProps"
  data={[
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The group title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "An SF Symbol for the title."
    },
    {
      "name": "controlGroupStyle",
      "type": "ControlGroupStyle",
      "default": "\"automatic\"",
      "description": "automatic, palette, navigation, menu, or compactMenu."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The controls."
    }
  ]}
/>

## DisclosureGroup

`DisclosureGroup` is an expanding section. `label` is a required non-empty
string; `isExpanded` with `onIsExpandedChange`, and `revision` for external
resets, controls the expansion.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Advanced() {
  const [open, setOpen] = useState(false)
  const [debug, setDebug] = useState(false)

  return (
    <iOS.DisclosureGroup label="Advanced" isExpanded={open} onIsExpandedChange={setOpen}>
      <iOS.Toggle label="Debug" isOn={debug} onIsOnChange={setDebug} />
    </iOS.DisclosureGroup>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#DisclosureGroupProps"
  data={[
    {
      "name": "label",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "isExpanded",
      "required": true,
      "type": "boolean",
      "description": "Whether the content shows."
    },
    {
      "name": "onIsExpandedChange",
      "required": true,
      "type": "(isExpanded: boolean) => void",
      "description": "A native tap, with the new state."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isExpanded to reset it from outside."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The content shown when expanded."
    }
  ]}
/>

## Divider

`Divider` draws a hairline between rows. It takes view props and `swiftStyle`,
holds no content, and must be inside a native container.

```tsx
import { iOS } from 'one/ios'

function Split() {
  return (
    <iOS.VStack>
      <iOS.Text text="Above" />
      <iOS.Divider />
      <iOS.Text text="Below" />
    </iOS.VStack>
  )
}
```

## Link

`Link` opens `destination` with an optional `label` or children. The
destination must be a non-empty, parseable URL string, and the link needs a
label or children.

```tsx
import { iOS } from 'one/ios'

function Docs() {
  return <iOS.Link destination="https://onestack.dev" label="Docs" />
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#LinkProps"
  data={[
    {
      "name": "destination",
      "required": true,
      "type": "string",
      "description": "The URL to open."
    },
    {
      "name": "label",
      "type": "string",
      "description": "The link text."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Custom content in place of label."
    }
  ]}
/>

## LabeledContent

`LabeledContent` shows a `label` with a `value` string, an optional
`systemImage`, and optional children for a custom value view. Pass either
`value` or children, and at least one: both or neither throws.

```tsx
import { iOS } from 'one/ios'

function Storage() {
  return <iOS.LabeledContent label="Storage" value="42 GB free" systemImage="star" />
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#LabeledContentProps"
  data={[
    {
      "name": "label",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "value",
      "type": "string",
      "description": "The trailing value."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "A custom value view in place of value."
    }
  ]}
/>

## GlassEffect

`GlassEffect` is SwiftUI's `.glassEffect(_:in:)` on its children. Give a standalone
`GlassEffect` a height or a flex parent: the surface fills the box it receives.
Glass needs iOS 26 or newer and draws nothing before it; for a surface that falls
back to a material, use `UI.Glass`. `identity` removes the glass while keeping
the children, and `cornerRadius` needs `shape="roundedRectangle"`. Set the color
scheme with `swiftStyle={{ environmentColorScheme }}`.

```tsx
import { iOS } from 'one/ios'

function GlassCard() {
  return (
    <iOS.GlassEffect glass="regular" shape="roundedRectangle" cornerRadius={16}>
      <iOS.Text text="Now playing" />
    </iOS.GlassEffect>
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#GlassEffectProps"
  data={[
    {
      "name": "glass",
      "type": "GlassEffect",
      "default": "regular",
      "description": "regular, clear, or identity."
    },
    {
      "name": "shape",
      "type": "GlassEffectShape",
      "description": "capsule, circle, containerRelativeShape, ellipse, rectangle, or roundedRectangle."
    },
    {
      "name": "cornerRadius",
      "type": "number",
      "description": "Rounds the shape explicitly."
    },
    {
      "name": "interactive",
      "type": "boolean",
      "default": "false",
      "description": "Reacts to touches."
    },
    {
      "name": "tint",
      "type": "ColorValue",
      "description": "Tints the glass."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The content on the glass."
    }
  ]}
/>

## GlassEffectContainer

`GlassEffectContainer` groups nearby SwiftUI glass effects so the system can
merge them. It needs iOS 26 or newer. `spacing` is an optional finite number
in points; omit it to keep SwiftUI's own default spacing.

```tsx
import { iOS } from 'one/ios'

function GlassBar({ add, filter }: { add: () => void; filter: () => void }) {
  return (
    <iOS.GlassEffectContainer spacing={12}>
      <iOS.HStack spacing={8}>
        <iOS.Button label="Add" onPress={add} swiftStyle={{ glassEffect: 'regular' }} />
        <iOS.Button label="Filter" onPress={filter} swiftStyle={{ glassEffect: 'regular' }} />
      </iOS.HStack>
    </iOS.GlassEffectContainer>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#GlassEffectContainerProps"
  data={[
    {
      "name": "spacing",
      "type": "number",
      "description": "How close glass shapes must be to merge."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for this view, such as padding, background, and frame."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Views with glass effects."
    }
  ]}
/>

## Overlay, Overlay.Content

`Overlay` layers its children over the views behind it with an `alignment`
from the ZStack alignments. `Overlay.Content` marks the overlay subtree; the
overlay takes at most one. Native controls in that subtree can call their
React handlers. Alignment uses the base view's SwiftUI frame: for a full-size
`bottomTrailing` overlay, give the base a native
`swiftStyle.frameWithWidthAndHeightAndAlignment` frame, since a `style`
on the outer host alone does not enlarge an intrinsic `Text` base.

```tsx
import { iOS } from 'one/ios'

function Badged({ open }: { open: () => void }) {
  return (
    <iOS.Overlay alignment="topTrailing">
      <iOS.Label label="Inbox" systemImage="tray" />
      <iOS.Overlay.Content>
        <iOS.Button label="3" onPress={open} />
      </iOS.Overlay.Content>
    </iOS.Overlay>
  )
}
```

<PropsTable
  title="Props"
  source="groupTypes.ts#OverlayProps"
  data={[
    {
      "name": "alignment",
      "type": "ZStackAlignment",
      "description": "Where the overlay sits on the base view."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The base view and one Overlay.Content."
    }
  ]}
/>

<PropsTable
  title="Overlay.Content"
  source="groupTypes.ts#OverlayContentProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The overlay subtree."
    }
  ]}
/>

## ViewSlot, ViewSlot.Content

`ViewSlot` hosts a native view modifier slot: `name` picks the SwiftUI slot
(background, mask, alert, list row background, safe-area insets and bars,
accessibility, and the rest) and `options` carries that slot's parameters.
`ViewSlot.Content` marks the slot subtree, exactly one per slot. Unknown names
and slots newer than the device iOS throw. The slot content can contain
interactive native controls. Like a `ZStack`, a standalone `ViewSlot` or
`Overlay` reports the height SwiftUI measured to One's layout.

```tsx
import { iOS } from 'one/ios'

function PinnedAction({ continueFlow }: { continueFlow: () => void }) {
  return (
    <iOS.ViewSlot name="safeAreaInsetWithVerticalEdge" options={{ edge: 'bottom' }}>
      <iOS.Text text="Content" />
      <iOS.ViewSlot.Content>
        <iOS.Button label="Continue" onPress={continueFlow} />
      </iOS.ViewSlot.Content>
    </iOS.ViewSlot>
  )
}
```

For a side inset, use `name="safeAreaInsetWithHorizontalEdge"` with
`options={{ edge: 'leading' }}` or `options={{ edge: 'trailing' }}`. On iOS
26 or newer, `safeAreaBarWithVerticalEdge` accepts `options={{ edge: 'top' }}`
or `options={{ edge: 'bottom' }}`, and `safeAreaBarWithHorizontalEdge` accepts
`options={{ edge: 'leading' }}` or `options={{ edge: 'trailing' }}`. Put the
bar's native controls in `ViewSlot.Content`.

Slots also expose supported optional SwiftUI arguments. For example,
`safeAreaInsetWithVerticalEdge` accepts
`options={{ edge: 'bottom', alignment: 'trailing', spacing: 0 }}`. Omitting
`alignment` or `spacing` keeps SwiftUI's defaults; `spacing: 0` explicitly
removes the gap. The generated options type lists the arguments for each slot.

## SwipeActions, SwipeActions.Actions

`SwipeActions` wraps a `List` row to add swipe actions.
`SwipeActions.Actions` groups the action buttons with `edge` (`'leading'` or
`'trailing'`) and `allowsFullSwipe`. At most one `Actions` group per edge; a
full swipe runs the first action unless `allowsFullSwipe` is false.

```tsx
import { iOS } from 'one/ios'

function MessageRow({ pinMessage, archiveMessage }: { pinMessage: () => void; archiveMessage: () => void }) {
  return (
    <iOS.List>
      <iOS.SwipeActions>
        <iOS.Text text="Message" />
        <iOS.SwipeActions.Actions edge="leading" allowsFullSwipe={false}>
          <iOS.Button label="Pin" onPress={pinMessage} />
        </iOS.SwipeActions.Actions>
        <iOS.SwipeActions.Actions edge="trailing">
          <iOS.Button label="Archive" onPress={archiveMessage} />
        </iOS.SwipeActions.Actions>
      </iOS.SwipeActions>
    </iOS.List>
  )
}
```

<PropsTable
  title="SwipeActions"
  source="groupTypes.ts#SwipeActionsProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The row and its Actions groups."
    }
  ]}
/>

<PropsTable
  title="SwipeActions.Actions"
  source="groupTypes.ts#SwipeActionsActionsProps"
  data={[
    {
      "name": "edge",
      "type": "SwipeActionsEdge",
      "default": "\"trailing\"",
      "description": "leading or trailing."
    },
    {
      "name": "allowsFullSwipe",
      "type": "boolean",
      "default": "true",
      "description": "A full swipe runs the first action."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The action buttons."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI groups | Throws | Throws |
| Glass | iOS 26 up | None | None |
| Slots | Native slots | None | None |

## Limits and gotchas

- **Slots take one content marker.** `Overlay` takes at most one
  `Overlay.Content`, `ViewSlot` exactly one `ViewSlot.Content`, and
  `SwipeActions` at most one `Actions` group per edge.
- **`Divider` needs a container.** Rendering one outside a native container
  throws, as does giving it children.
- **Links and labeled rows need content.** A `Link` needs a label or children
  plus a parseable URL; `LabeledContent` needs exactly one of `value` and
  children.
- **New views gate on iOS.** `ViewThatFits` needs iOS 16, glass views iOS 26,
  and every slot name is checked against the device version.
