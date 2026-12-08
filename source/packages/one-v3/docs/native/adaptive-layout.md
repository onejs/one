---
title: Adaptive Layout
description: Size classes, foldable hinges, reserved regions, and window segments
---

Phones, tablets, split screens, and foldables give an app windows of very
different shapes. These hooks tell a layout which one it has:

- **Size class**: whether the window is `compact` or `regular` in each axis.
  Branch on this rather than raw width.
- **Hinge**: a foldable's posture and angle.
- **Reserved regions**: areas inside your layout that content should avoid,
  such as a fold across the middle or a camera on an inner display, and the
  **window segments** they leave free.

The hooks are named imports from `one`, and the first render already has
real readings.

## Usage

```tsx
import { useSizeClass } from 'one'

function Inbox() {
  const { horizontal } = useSizeClass()
  return horizontal === 'regular' ? <SplitInbox /> : <StackedInbox />
}
```

`useSizeClass` re-renders when the window changes class, for example when an
iPad app enters split view or a foldable opens.

## How it works

Size class and hinge come from a Nitro module, `OneAdaptive`. The first render
reads both synchronously from native code, so it never shows a default and
then flips. The first component that subscribes starts the native monitor;
when the last one unmounts the monitor stops, and the next subscriber reads a
fresh value.

- **iOS** reads the window scene's `horizontalSizeClass` and
  `verticalSizeClass` traits and re-reads them when the trait collection
  changes (rotation, split view, Stage Manager). The hinge comes from
  `UIHingeInteraction` on iOS 27.1 and later.
- **Android** applies the Jetpack window size class breakpoints to the
  activity's `WindowMetrics`: width below 600dp is compact, height below
  480dp is compact, anything else is regular. It re-reads on configuration
  and window metrics changes. The hinge posture comes from Jetpack
  WindowManager's `FoldingFeature` (`FLAT` is fully open, `HALF_OPENED` is
  partially open) and the angle from the hinge sensor.

Reserved regions come from a native view, `UI.ReservedRegions.Provider`,
that reports the regions inside its own bounds. On iOS 27.1 they are UIKit's
`reservedRegions` and update as the hinge moves. On Android a fold from
Jetpack WindowManager is a `division`, active while it separates or fully
covers the display and inactive while the device lies flat, and each display
cutout is an `occlusion`. Window segments are computed in JavaScript: each
active division that spans the provider edge to edge cuts it in two.

## API reference

<PropsTable
  title="Hooks and readers"
  data={[
    {
      "name": "useSizeClass",
      "type": "() => SizeClass",
      "description": "The window size class, live."
    },
    {
      "name": "getSizeClass",
      "type": "() => Promise<SizeClass>",
      "description": "Read the size class once."
    },
    {
      "name": "useHinge",
      "type": "() => HingeState | null",
      "description": "The hinge, live. null on a device without one."
    },
    {
      "name": "getHinge",
      "type": "() => Promise<HingeState | null>",
      "description": "Read the hinge once."
    },
    {
      "name": "onHingeChange",
      "type": "(callback: (hinge: HingeState | null) => void) => () => void",
      "description": "Subscribe outside React. Returns the unsubscribe function."
    },
    {
      "name": "useReservedRegions",
      "type": "(options?: ReservedRegionOptions) => readonly ReservedRegion[]",
      "description": "Regions in the nearest provider. Active ones only unless includeInactive is set."
    },
    {
      "name": "useReservedRegionsReady",
      "type": "() => boolean",
      "description": "True once the provider has its first native reading, even an empty one."
    },
    {
      "name": "useWindowSegments",
      "type": "() => readonly WindowSegment[]",
      "description": "The free parts of the provider. Empty until ready."
    },
    {
      "name": "useSpanning",
      "type": "() => boolean",
      "description": "Whether an active division splits the provider."
    }
  ]}
/>

<PropsTable
  title="SizeClass"
  source="adaptive/types.ts#SizeClass"
  data={[
    {
      "name": "horizontal",
      "type": "UserInterfaceSizeClass",
      "description": "compact, regular, or unspecified."
    },
    {
      "name": "vertical",
      "type": "UserInterfaceSizeClass",
      "description": "compact, regular, or unspecified."
    }
  ]}
/>

<PropsTable
  title="HingeState"
  source="adaptive/types.ts#HingeState"
  data={[
    {
      "name": "status",
      "type": "HingeStatus",
      "description": "unknown, closed, partiallyOpen, or fullyOpen."
    },
    {
      "name": "angle",
      "type": "number",
      "description": "The hinge angle in radians."
    }
  ]}
/>

<PropsTable
  title="ReservedRegion"
  source="adaptive/types.ts#ReservedRegion"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Stable for the life of the region."
    },
    {
      "name": "kind",
      "type": "ReservedRegionKind",
      "description": "division: a fold not to straddle. occlusion: a cutout or control that hides content."
    },
    {
      "name": "frame",
      "type": "{ x: number; y: number; width: number; height: number }",
      "description": "The region including margins, in the provider's points."
    },
    {
      "name": "margins",
      "type": "{ top: number; left: number; bottom: number; right: number }",
      "description": "Room kept around the region for interactive content."
    },
    {
      "name": "isActive",
      "type": "boolean",
      "description": "Whether the region applies right now."
    }
  ]}
/>

<PropsTable
  title="ReservedRegionOptions"
  source="adaptive/types.ts#ReservedRegionOptions"
  data={[
    {
      "name": "kind",
      "type": "ReservedRegionKind",
      "description": "Return only divisions or only occlusions."
    },
    {
      "name": "includeInactive",
      "type": "boolean",
      "description": "Also return regions that do not apply right now."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Size class | Scene traits | Width and height breakpoints | Always regular |
| Hinge | iOS 27.1 and later | Fold posture and hinge sensor | Always null |
| Reserved regions | iOS 27.1 and later | Folds and cutouts | None |
| Region margins | Reported | Always 0 | None |

## Limits and gotchas

- **`unspecified` is a real value.** Treat it like `compact` unless you know
  better, so an unusual window gets the narrow layout.
- **A hinge sensor without a fold reads closed only at 0°.** On Android, when
  the window has no `FoldingFeature`, the status is `closed` only for an
  official 0° sensor reading and `unknown` otherwise, with the sensor angle
  kept. A device with no hinge at all reads `null`.
- **Segments need a full-window provider.** Window segments are computed
  inside the provider's bounds, so wrap the screen, not a child view.
- **Unsubscribe `onHingeChange`.** Call the function it returns when the owner
  unmounts. The hooks clean up on their own.

## Examples

### Lay out around a fold

```tsx
import { useWindowSegments, type WindowSegment } from 'one'
import * as UI from 'one/ui'

function Board() {
  const segments = useWindowSegments()
  if (segments.length < 2) return <Canvas />
  const [first, second] = segments
  return (
    <div style={{ flex: 1 }}>
      <div style={place(first)}><Canvas /></div>
      <div style={place(second)}><Palette /></div>
    </div>
  )
}

function place({ x, y, width, height }: WindowSegment) {
  return { position: 'absolute', left: x, top: y, width, height } as const
}

export default function Screen() {
  return (
    <UI.ReservedRegions.Provider style={{ flex: 1 }}>
      <Board />
    </UI.ReservedRegions.Provider>
  )
}
```

Each segment is a rect in the provider's coordinates, so it maps straight to
an absolutely positioned view. When nothing splits the screen there is one
segment, and the canvas fills it.

### React to the hinge outside React

```tsx
import { onHingeChange } from 'one'

const stop = onHingeChange((hinge) => {
  if (hinge?.status === 'partiallyOpen') pauseVideo()
})
```

The callback gets `null` on a device without a hinge, so check before reading
`status`.

## ArrangementView

`iOS.ArrangementView` hosts SwiftUI's `ArrangementView` on iOS 27.1 and
later, and throws on earlier versions. It places a primary and a secondary
pane side by side (`split`), one over the other (`overlay`), or lets SwiftUI
choose for the window (`automatic`). On web it renders the two panes in a
row.

```tsx
import { iOS } from 'one/ios'

function Workspace() {
  return (
    <iOS.ArrangementView
      arrangementViewStyle="split"
      splitArrangementLayoutRatio={0.5}
      primary={<Chat />}
      secondary={<Preview />}
    />
  )
}
```

Each pane can also be a child, `ArrangementView.Primary` and
`ArrangementView.Secondary`, which take the same split and overlay props to
size that pane alone. `Leading` and `Detail` are aliases for them.

<PropsTable
  title="iOS.ArrangementView"
  source="arrangementTypes.ts#ArrangementViewProps"
  data={[
    {
      "name": "primary",
      "type": "ReactNode",
      "description": "The first pane."
    },
    {
      "name": "secondary",
      "type": "ReactNode",
      "description": "The second pane."
    },
    {
      "name": "leading",
      "type": "ReactNode",
      "description": "Alias of primary."
    },
    {
      "name": "detail",
      "type": "ReactNode",
      "description": "Alias of secondary."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Primary and Secondary panes, as an alternative to the props."
    },
    {
      "name": "arrangementViewStyle",
      "type": "ArrangementViewStyle",
      "default": "\"automatic\"",
      "description": "automatic, split, or overlay, optionally with the axes it applies to."
    },
    {
      "name": "splitArrangementLayoutRatio",
      "type": "SplitLayoutRatio",
      "description": "The share of space for the split panes, as a number or per-axis bounds."
    },
    {
      "name": "splitArrangementLayoutSize",
      "type": "SplitLayoutSize",
      "description": "Minimum, ideal, and maximum pane sizes in points."
    },
    {
      "name": "splitArrangementFixedLayoutSize",
      "type": "SplitFixedLayoutSize",
      "description": "Keep the split size fixed, per axis."
    },
    {
      "name": "overlayArrangementEdge",
      "type": "OverlayArrangementEdge",
      "description": "Where the overlay pane sits: top or bottom."
    },
    {
      "name": "onHingeChange",
      "type": "(hinge: HingeState | null) => void",
      "description": "The hinge changed while this view is mounted."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Defaults to flex: 1."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers for the arrangement."
    },
    {
      "name": "testID",
      "type": "string",
      "description": "Test identifier."
    }
  ]}
/>
