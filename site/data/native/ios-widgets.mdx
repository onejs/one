---
title: iOS Widgets
description: Home Screen widgets on iOS and Android, and Live Activities on iOS
---

<NativeHero
  src="/native/ios-widgets.webp"
  alt="One Home Screen widget with content written from React"
/>

`one/widgets` provides `Widgets` for Home Screen content on iOS and Android
and `LiveActivities` for updates on the iOS Lock Screen and Dynamic Island.
`write`, `start`, and `update` take data records. Their `*View` variants
take layouts written in JSX with `WidgetUI`.

Configure `native.app.ios.widgets` and rebuild each app. On iOS, One packages
`PlugIns/OneWidgets.appex` with the app's bundle identifier plus `.widgets`.
For example, sign the extension for `com.example.reader` as
`com.example.reader.widgets`. The app and extension share an App Group.

## Usage

```tsx
import { LiveActivities, Widgets } from 'one/widgets'

async function showDelivery() {
  await Widgets.write({ title: 'Delivery', value: '12:40', subtitle: 'Arriving' })
  const id = await LiveActivities.start('Delivery', { status: 'En route', value: '12:40' })
  await LiveActivities.update(id, { status: 'Arriving', value: '12:35' })
}
```

## How it works

On iOS the calls go to a native module generated from the `widgets`
config, which writes widget data to the shared App Group and drives
ActivityKit. Without the config, or on a build that predates it, the
module is missing and every call rejects. JSX layouts are encoded to JSON
that the widget extension's Swift decoder reads; unknown elements, bad
style values, and non-hex colors throw in JavaScript, where you can see
the error. An encoded Live Activity layout must fit in 3,500 UTF-8 bytes.

A `WidgetUI.Button` runs an App Intent without opening the app and queues
its `action` and `value` in the App Group. The app reads queued taps with
`Widgets.claimActions()`, which also clears them. `Widgets.onAction` listens
while the app is running. A tap does not start a JavaScript worker.

On web there is no widget surface: widget writes and activity updates and
endings resolve without effect, `claimActions` and `pushToken` resolve
empty, and listeners never fire. Starting an activity rejects with
`LiveActivities.start needs an iOS or Android build`. On macOS every call
rejects.

On Android the same `native.app.ios.widgets` block adds a home screen
widget sized from its families (small is 2x2 cells, medium 4x2, large
4x4). Accessory families have no Android widget. One uses `RemoteViews`
to draw the latest `write` or `writeView` on every pinned copy. A
`WidgetUI.Button` queues its action for `claimActions` and `onAction`
without opening the app. Android draws no SF Symbols, so `writeView`
rejects a layout containing `WidgetUI.Image`, and Live Activities reject
there.

## Widgets

`one/widgets` writes the widget's content. Data payloads are `{ title,
value, subtitle }`. The `*View` variants take a WidgetUI layout instead.

| Function | Signature |
|----------|-----------|
| `write` | `(data: { title: string; value: string; subtitle: string }) => Promise<void>` |
| `writeView` | `(view: ReactNode) => Promise<void>` |
| `claimActions` | `() => Promise<WidgetActionEvent[]>` (returns and clears queued button taps) |
| `onAction` | `(listener: (event: WidgetActionEvent) => void) => () => void` |

A `WidgetActionEvent` is `{ id, action, value, timestampMs }`, where
`value` is the button's `value` or `null`.

```tsx
import { WidgetUI, Widgets } from 'one/widgets'

async function refreshWidget() {
  await Widgets.write({ title: 'Delivery', value: '12:40', subtitle: 'Arriving' })
  await Widgets.writeView(
    <WidgetUI.VStack style={{ padding: 12 }}>
      <WidgetUI.Text>Delivery 12:40</WidgetUI.Text>
    </WidgetUI.VStack>
  )
}
```

## LiveActivities

`one/widgets` manages Live Activities. State is `{ status: string;
value: string }`; push token events are `{ id: string; token: string }`.
`push` opts into push updates.

| Function | Signature |
|----------|-----------|
| `start` | `(title: string, state, push?: boolean) => Promise<string>` (resolves the activity id) |
| `startView` | `(title: string, view: ActivityView, push?: boolean, url?: string) => Promise<string>` (`url` opens when the activity is tapped) |
| `update` | `(id: string, state) => Promise<void>` |
| `updateView` | `(id: string, view: ActivityView) => Promise<void>` |
| `end` | `(id: string) => Promise<void>` |
| `pushToken` | `(id: string) => Promise<string \| null>` |
| `onPushToken` | `(listener: (event) => void) => () => void` (returns an unsubscribe function) |
| `contentState` | `(view: ActivityView) => ActivityContentState` (the encoded state, for a server sending push updates) |

An `ActivityView` places a `WidgetUI` tree in each Live Activity region:

<PropsTable
  title="ActivityView"
  source="widgets/view.ts#ActivityView"
  data={[
    {
      "name": "lockScreen",
      "required": true,
      "type": "ReactNode",
      "description": "The Lock Screen banner."
    },
    {
      "name": "compactLeading",
      "type": "ReactNode",
      "description": "Left of the camera in the compact Dynamic Island."
    },
    {
      "name": "compactTrailing",
      "type": "ReactNode",
      "description": "Right of the camera in the compact Dynamic Island."
    },
    {
      "name": "minimal",
      "type": "ReactNode",
      "description": "The Dynamic Island when another activity shares it."
    },
    {
      "name": "expandedLeading",
      "type": "ReactNode",
      "description": "The expanded Dynamic Island, leading side."
    },
    {
      "name": "expandedTrailing",
      "type": "ReactNode",
      "description": "The expanded Dynamic Island, trailing side."
    },
    {
      "name": "expandedBottom",
      "type": "ReactNode",
      "description": "The expanded Dynamic Island, below the sides."
    }
  ]}
/>

```tsx
import { useEffect } from 'react'
import { LiveActivities } from 'one/widgets'

function DeliveryActivity() {
  useEffect(() => LiveActivities.onPushToken((event) => console.log(event.id, event.token)), [])

  async function begin() {
    const id = await LiveActivities.start('Delivery', { status: 'En route', value: '12:40' }, true)
    await LiveActivities.update(id, { status: 'Arriving', value: '12:35' })
    await LiveActivities.end(id)
  }

  return null
}
```

## WidgetUI

`WidgetUI` builds widget content. A layout needs a WidgetUI root;
anything else throws `Widget JSX needs a WidgetUI root`. Only WidgetUI
primitives and pure components are allowed inside. One reads them as data
rather than rendering them, so the React Compiler leaves a module that uses
WidgetUI primitives uncompiled; it needs no `'use no memo'`. Each element
takes a `style` with optional `children`:

| Element | Props |
| --- | --- |
| `Text`, `VStack`, `HStack`, `ZStack` | `children` |
| `Spacer`, `Divider` | none |
| `Image` | `systemName`, an SF Symbol |
| `Progress`, `Gauge` | `value`, with optional `total` |
| `Circle`, `Rectangle`, `RoundedRectangle` | optional `fill` hex and `cornerRadius` |
| `Link` | `url`, an absolute URL, with children |
| `Button` | `action`, a non-empty string, optional `value`, with children |

<PropsTable
  title="WidgetStyle"
  source="widgets/view.ts#WidgetStyle"
  data={[
    {
      "name": "color",
      "type": "string",
      "description": "The text and symbol color."
    },
    {
      "name": "backgroundColor",
      "type": "string",
      "description": "The fill behind the element."
    },
    {
      "name": "fontSize",
      "type": "number",
      "description": "The text size in points."
    },
    {
      "name": "fontWeight",
      "type": "\"regular\" | \"medium\" | \"semibold\" | \"bold\"",
      "description": "The text weight."
    },
    {
      "name": "fontDesign",
      "type": "\"default\" | \"rounded\" | \"serif\" | \"monospaced\"",
      "description": "The system font design."
    },
    {
      "name": "padding",
      "type": "number",
      "description": "Space inside the element on every side."
    },
    {
      "name": "borderRadius",
      "type": "number",
      "description": "Rounds the background."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between a stack's children."
    },
    {
      "name": "width",
      "type": "number",
      "description": "A fixed width."
    },
    {
      "name": "height",
      "type": "number",
      "description": "A fixed height."
    },
    {
      "name": "opacity",
      "type": "number",
      "description": "From 0 to 1."
    },
    {
      "name": "lineLimit",
      "type": "number",
      "description": "The most lines a Text shows."
    },
    {
      "name": "alignment",
      "type": "\"leading\" | \"center\" | \"trailing\"",
      "description": "How a stack aligns its children."
    }
  ]}
/>

Style values must survive the Swift decoder, which reads numbers as Double,
`lineLimit` as Int, and colors as six-digit hex like `#1685B1`. Anything
else fails the whole layout decode, so the encoder rejects it in JavaScript.

```tsx
import { WidgetUI, Widgets } from 'one/widgets'

async function widgetPreview() {
  await Widgets.writeView(
    <WidgetUI.HStack style={{ spacing: 8 }}>
      <WidgetUI.Image systemName="star" />
      <WidgetUI.Text style={{ color: '#1685B1', lineLimit: 1 }}>Delivery 12:40</WidgetUI.Text>
    </WidgetUI.HStack>
  )
}
```

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Widget writes | WidgetKit | RemoteViews, no SF Symbols | No-op |
| Start a Live Activity | Activity ID | Rejects | Rejects |
| Read a push token | Push token or `null` | `null` | `null` |

On an iOS 27 simulator, Home Screen widgets render and update both typed
payloads and JSX content. Live Activities render, update and end with both
forms on the Lock Screen. Expanded Dynamic Island content has been verified
with JSX. Compact and minimal Dynamic Island presentations, scalar content
in the Dynamic Island, and a physically locked device remain unverified.

The app and WidgetKit extension must use the same App Group and have the
required signing capabilities. A successful write alone does not prove that
the system widget has rendered the new content.

## Limits and gotchas

- **Widget copies share content.** Each write replaces the current snapshot
  for all copies. On Android, include at least one Home Screen family in
  the configuration or widget writes reject.
- **Activity layouts cap at 3,500 bytes.** The encoded JSX for a Live
  Activity must fit, or `startView` and `updateView` throw.
- **Encoders throw early.** Unknown elements, bad style values, and non-hex
  colors fail in JavaScript before anything reaches native.
