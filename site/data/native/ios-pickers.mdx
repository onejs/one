---
title: iOS Pickers
description: SwiftUI Picker, DatePicker, MultiDatePicker, ColorPicker, PhotosPicker, and FileImporter under one/ios
---

<NativeHero
  src="/native/ios-pickers.webp"
  alt="one/ios Picker, DatePicker, and ColorPicker in a native SwiftUI form"
/>

`one/ios` value pickers and system choosers are SwiftUI's own: `Picker`,
`DatePicker`, `MultiDatePicker`, and `ColorPicker` for controlled values, and
`PhotosPicker` and `FileImporter` for the system photo library and file
browser. The value pickers take a selection, a change callback, and a
`revision` for resets from the outside; invalid values throw during render.

Use these when iOS should present its own chooser: a segmented option row,
a calendar date, a color well, the photo library, or the document browser.
They are iOS only.

## Usage

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

export function TripForm() {
  const [seat, setSeat] = useState('window')
  const [date, setDate] = useState(() => new Date())

  return (
    <iOS.Form style={{ flex: 1 }}>
      <iOS.Section>
        <iOS.Picker
          label="Seat"
          selection={seat}
          onSelectionChange={setSeat}
          swiftStyle={{ pickerStyle: 'segmented' }}
        >
          <iOS.Text text="Window" swiftStyle={{ tag: 'window' }} />
          <iOS.Text text="Aisle" swiftStyle={{ tag: 'aisle' }} />
        </iOS.Picker>
        <iOS.DatePicker
          label="Departure"
          selection={date}
          onSelectionChange={setDate}
          in={[new Date(), new Date(4001, 0, 1)]}
        />
      </iOS.Section>
    </iOS.Form>
  )
}
```

Each pick reports its value, and the state update moves the picker to
match. To reset a selection from outside, set the new value and increase
`revision` in the same render.

Every picker also accepts `accessibilityLabel`, `accessibilityHint`,
`accessibilityValue`, `testID`, `style`, `onLayout`, and `swiftStyle`.

## How it works

Value pickers keep their selection in a native model with an event count and a
revision. A native pick bumps the count and reports the new value; JavaScript
calls the change handler and acknowledges the event. Raising `revision` with a
new selection resets the picker from the outside. Option tags, bounds, and
formats are validated in JavaScript before anything reaches native, so a bad
value throws during render with a JavaScript stack.

Dates cross the bridge as timestamps. `DatePicker` keeps full precision, while
`MultiDatePicker` reduces each date to day components in the device calendar,
so same-day duplicates collapse into one date and the time of day does not
survive the round trip. Styles use SwiftUI names checked against the device's
iOS version.

## Picker

`Picker` picks one string from its option children. Each option is a `Text`
view whose `swiftStyle.tag` is its value, as in SwiftUI's `Picker`
content builder. Tags must be unique and the selection must match one tag.
Options must be direct `Text` children; `Text` inside a fragment or a
custom wrapper component is rejected, so map option data straight to
`Text`.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function SeatPicker() {
  const [seat, setSeat] = useState('window')

  return (
    <iOS.Picker
      label="Seat"
      selection={seat}
      onSelectionChange={setSeat}
      swiftStyle={{ pickerStyle: 'segmented', maxWidth: Infinity }}
    >
      <iOS.Text text="Window" swiftStyle={{ tag: 'window' }} />
      <iOS.Text text="Aisle" swiftStyle={{ tag: 'aisle' }} />
    </iOS.Picker>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#PickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "string",
      "description": "The selected option tag."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native pick, with the new value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The row title."
    }
  ]}
/>

`pickerStyle` and `disabled` are SwiftUI modifiers set through `swiftStyle`.
`pickerStyle` is `automatic`, `menu`, `segmented`, `inline`, `wheel`, `palette`,
`tabs`, or `navigationLink`.

Outside a Form, a segmented picker keeps its natural width. Pass
`swiftStyle={{ pickerStyle: 'segmented', maxWidth: Infinity }}` to fill the row,
which is SwiftUI's `.frame(maxWidth: .infinity)`. Inside a Form row it fills on
its own.

## DatePicker

`DatePicker` picks a `Date`. The selection must lie within `in`, and the
lower bound must not be after the upper bound, or the picker throws. An
unset `in` spans Foundation's `distantPast` to `distantFuture` (years 1
to 4001).

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Departure() {
  const [date, setDate] = useState(() => new Date())

  return (
    <iOS.DatePicker
      label="Departure"
      selection={date}
      onSelectionChange={setDate}
      in={[new Date(), new Date(4001, 0, 1)]}
      displayedComponents="date"
      swiftStyle={{ datePickerStyle: 'compact' }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#DatePickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "Date",
      "description": "The selected date."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: Date) => void",
      "description": "A native pick, with the new date."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The row title."
    },
    {
      "name": "in",
      "type": "readonly [Date, Date]",
      "description": "The allowed range as [lower, upper]. Year 1 through 4001 when unset."
    },
    {
      "name": "displayedComponents",
      "type": "\"date\" | \"hourAndMinute\" | \"dateAndTime\"",
      "default": "\"dateAndTime\"",
      "description": "Which parts people pick."
    }
  ]}
/>

`datePickerStyle` and `disabled` are SwiftUI modifiers set through
`swiftStyle`. `datePickerStyle` is `automatic`, `compact`, `graphical`, or
`wheel`.

## MultiDatePicker

`MultiDatePicker` picks any number of days. The selection is day-precision in
the device calendar: same-day duplicates collapse into one date, and the time
of day does not survive the round trip.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function TripDays() {
  const [days, setDays] = useState<Date[]>([new Date(2026, 9, 12)])

  return (
    <iOS.MultiDatePicker
      label="Trip days"
      selection={days}
      onSelectionChange={(picked) => setDays([...picked])}
      in={[new Date(2026, 9, 1), new Date(2026, 9, 31)]}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#MultiDatePickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "readonly Date[]",
      "description": "The selected days."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: readonly Date[]) => void",
      "description": "A native pick, with the new days."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The row title."
    },
    {
      "name": "in",
      "type": "readonly [Date, Date]",
      "description": "The allowed range as [lower, upper]. Year 1 through 4001 when unset."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

Every date must be valid and lie within `in`, and the lower bound must not
be after the upper bound, or the picker throws.

## ColorPicker

`ColorPicker` picks a color as a hex string: `#RRGGBB` or `#RRGGBBAA`.
Anything else throws during render.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Accent() {
  const [color, setColor] = useState('#0066CC')

  return (
    <iOS.ColorPicker
      label="Accent"
      selection={color}
      onSelectionChange={setColor}
      supportsOpacity={false}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ColorPickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "string",
      "description": "#RRGGBB or #RRGGBBAA. Anything else throws."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native pick, with the new color."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The row title."
    },
    {
      "name": "supportsOpacity",
      "type": "boolean",
      "default": "true",
      "description": "Shows the opacity slider."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## PhotosPicker

`PhotosPicker` is a button that opens the system photo library. `label` is
required at runtime; an empty label throws.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PhotoPicker({ addPhoto }: { addPhoto: (url: string) => void }) {
  const [error, setError] = useState('')

  return (
    <>
      <iOS.PhotosPicker
        label="Add photos"
        onPick={(url) => addPhoto(url)}
        onPickError={(message) => setError(message)}
        maxSelectionCount={5}
        filter="images"
      />
      <iOS.Text text={error} />
    </>
  )
}
```

`onPick` fires once per picked asset with a local file URL, its index, and the
total count; `onPickItemIdentifier` reports the same asset's Photos identifier
instead.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#PhotosPickerProps"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The button title. Required at runtime; an empty label throws."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "An SF Symbol shown with the title."
    },
    {
      "name": "onPick",
      "type": "(url: string, index: number, count: number) => void",
      "description": "Once per picked asset, with a local file URL."
    },
    {
      "name": "onPickItemIdentifier",
      "type": "(itemIdentifier: string, index: number, count: number) => void",
      "description": "Once per picked asset, with its Photos identifier."
    },
    {
      "name": "onPickError",
      "type": "(message: string) => void",
      "description": "An asset failed to load."
    },
    {
      "name": "maxSelectionCount",
      "type": "number",
      "default": "1",
      "description": "How many assets people may pick."
    },
    {
      "name": "selectionBehavior",
      "type": "PhotosPickerSelectionBehavior",
      "default": "\"default\"",
      "description": "default, ordered, continuous, or continuousAndOrdered."
    },
    {
      "name": "filter",
      "type": "\"any\" | \"images\" | \"videos\" | \"livePhotos\" | \"screenshots\" | \"screenRecordings\" | \"slomoVideos\" | \"timelapseVideos\" | \"cinematicVideos\" | \"depthEffectPhotos\" | \"bursts\" | \"panoramas\"",
      "default": "\"any\"",
      "description": "Which assets the library shows."
    },
    {
      "name": "preferredItemEncoding",
      "type": "EncodingDisambiguationPolicy",
      "default": "\"automatic\"",
      "description": "automatic, current, or compatible file encoding."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## FileImporter

`FileImporter` presents the system file browser while `isPresented` is true.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function ImportFile({ openFile }: { openFile: (url: string) => void }) {
  const [presented, setPresented] = useState(false)

  return (
    <>
      <iOS.Button label="Import" onPress={() => setPresented(true)} />
      <iOS.FileImporter
        isPresented={presented}
        onIsPresentedChange={setPresented}
        allowedContentTypes={['public.plain-text']}
        onCompletion={(completion) => {
          if (completion.type === 'success') openFile(completion.url)
        }}
      />
    </>
  )
}
```

A completion is `{ type: 'success', url, index, count }`,
`{ type: 'failed', message }`, or `{ type: 'cancelled' }`. With multiple
selection, `onCompletion` fires once per file.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#FileImporterProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the browser is shown."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "The browser closed."
    },
    {
      "name": "revision",
      "type": "number",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "onCompletion",
      "type": "(completion: FileImporterCompletion) => void",
      "description": "Once per file, or once on failure or cancel."
    },
    {
      "name": "allowedContentTypes",
      "type": "readonly string[]",
      "description": "Uniform type identifiers people may pick."
    },
    {
      "name": "allowsMultipleSelection",
      "type": "boolean",
      "description": "Allows more than one file."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI pickers | Throws | Throws |
| Choosers | System sheets | None | None |
| Dates | Device calendar | None | None |

## Limits and gotchas

- **Invalid values throw at render.** Option tags, date bounds, and the color
  hex format are checked in JavaScript before anything reaches native.
- **`navigationLink` style needs a NavigationStack.** Its choices push onto the
  enclosing stack.
- **Multi-date picks lose the time.** The selection reduces to day components
  in the device calendar, collapsing same-day duplicates.
- **The photo button needs a label.** An empty `PhotosPicker` label throws.
