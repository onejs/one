---
title: Presentations and Menus
description: SwiftUI Sheet, FullScreenCover, Popover, Alert, ConfirmationDialog, QuickLook, and menus under one/ios
---

<NativeHero
  src="/native/ios-presentations.webp"
  alt="one/ios Sheet at its medium detent over a list of trips, with a SwiftUI form inside"
/>

`one/ios` modal presentations and menus are presented by the system: `Sheet`,
`FullScreenCover`, `Popover`, `Alert`, `ConfirmationDialog`, and `QuickLook`
from SwiftUI, and `Menu` and `ContextMenu` built from UIKit menu elements.
Every presentation is controlled, with `isPresented`, an
`onIsPresentedChange` callback, and a `revision` for resets from the outside.

Use a sheet for detail over content, a full-screen cover for an immersive
task with its own close control, a popover for an anchored panel, an alert
or confirmation dialog for a short choice, and a menu for a list of
actions on a trigger. They are iOS only.

## Usage

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function TripDetails() {
  return <span>Departs Oct 14, 9:30 AM.</span>
}

export function TripScreen() {
  const [open, setOpen] = useState(false)

  return (
    <>
      <iOS.Button label="Details" onPress={() => setOpen(true)} />
      <iOS.Sheet
        isPresented={open}
        onIsPresentedChange={setOpen}
        presentationDetents={['medium', 'large']}
        presentationDragIndicator="visible"
      >
        <TripDetails />
      </iOS.Sheet>
    </>
  )
}
```

`onIsPresentedChange(false)` asks React to close the presentation, after a
swipe down or a tap outside. Accept it by setting the state, or decline it by
leaving `isPresented` true. To change the presentation from outside, set the
new value and increase `revision` in the same render.

## How it works

Presentations keep their flag in a native model with an event count and a
revision, like any controlled value. A native open or close request bumps the
count and reports the proposal; JavaScript calls the change handler and
acknowledges the event. The presentation moves only when the prop updates, so
leaving `isPresented` true declines a swipe-to-dismiss.

Sheets and covers host their children in a native content view; the sheet
chrome (detents, drag indicator, background, and sizing) is SwiftUI's.
`onDismiss` forwards SwiftUI's dismissal. Menus work differently: they take
an array of item data rendered as `UIMenu` and `UIAction` elements, and
report taps, toggle flips, and picker choices by item id.

## Sheet

`Sheet` presents its children in a sheet.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function DetailsSheet() {
  const [open, setOpen] = useState(false)

  return (
    <>
      <iOS.Button label="Details" onPress={() => setOpen(true)} />
      <iOS.Sheet
        isPresented={open}
        onIsPresentedChange={setOpen}
        presentationDetents={['medium', 'large']}
        presentationDragIndicator="visible"
      >
        <span>Departs Oct 14, 9:30 AM.</span>
      </iOS.Sheet>
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/sheetTypes.ts#SheetProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the sheet shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "A native open or close request."
    },
    {
      "name": "onDismiss",
      "type": "() => void",
      "description": "The sheet was dismissed."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "fitToContents",
      "type": "boolean",
      "default": "false",
      "description": "Size the sheet to its content. Needs automatic sizing and no detents."
    },
    {
      "name": "presentationDetents",
      "type": "readonly PresentationDetent[]",
      "default": "[\"large\"]",
      "description": "The heights the sheet rests at. Each must be unique."
    },
    {
      "name": "selectedDetent",
      "type": "PresentationDetent",
      "description": "The current detent, controlled. Pass with its callback."
    },
    {
      "name": "onSelectedDetentChange",
      "type": "(detent: PresentationDetent) => void",
      "description": "A drag to another detent."
    },
    {
      "name": "detentRevision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selectedDetent to reset it."
    },
    {
      "name": "presentationDragIndicator",
      "type": "Visibility",
      "default": "\"automatic\"",
      "description": "automatic, visible, or hidden."
    },
    {
      "name": "interactiveDismissDisabled",
      "type": "boolean",
      "default": "false",
      "description": "Blocks swiping the sheet away."
    },
    {
      "name": "presentationBackground",
      "type": "ColorValue",
      "description": "The sheet color. System material when unset."
    },
    {
      "name": "presentationBackgroundInteraction",
      "type": "PresentationBackgroundInteraction",
      "default": "\"automatic\"",
      "description": "Whether the screen behind takes touches. See below."
    },
    {
      "name": "presentationContentInteraction",
      "type": "PresentationContentInteraction",
      "default": "\"automatic\"",
      "description": "automatic, resizes, or scrolls: what a swipe on content does first."
    },
    {
      "name": "presentationSizing",
      "type": "PresentationSizing",
      "default": "\"automatic\"",
      "description": "automatic, fitted, form, or page."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The sheet content."
    }
  ]}
/>

A `PresentationDetent` is `'medium'`, `'large'`, `{ fraction }` from 0 to 1,
or `{ height }` in points. At least one detent is required and each must be
unique, and a selected detent must be one of `presentationDetents`.
`presentationBackgroundInteraction` is `'automatic'`, `'enabled'`,
`'disabled'`, or `{ enabledUpThrough: detent }`, which lets the screen behind
take touches until the sheet grows past that detent; the detent must be one of
`presentationDetents`.

## FullScreenCover

`FullScreenCover` covers the screen. It has no detents and no swipe to
dismiss, so the content needs its own close control.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PlayerCover() {
  const [open, setOpen] = useState(false)

  return (
    <>
      <iOS.Button label="Play" onPress={() => setOpen(true)} />
      <iOS.FullScreenCover isPresented={open} onIsPresentedChange={setOpen}>
        <div style={{ flex: 1 }}>
          <button type="button" onClick={() => setOpen(false)}>Close</button>
        </div>
      </iOS.FullScreenCover>
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/sheetTypes.ts#FullScreenCoverProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the cover shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "A native open or close request."
    },
    {
      "name": "onDismiss",
      "type": "() => void",
      "description": "The cover was dismissed."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The cover content."
    }
  ]}
/>

## Popover

`Popover` anchors a popover to its children. On an iPhone it shows as a sheet
unless `presentationCompactAdaptation` says otherwise.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function FilterPopover() {
  const [open, setOpen] = useState(false)

  return (
    <iOS.Popover
      isPresented={open}
      onIsPresentedChange={setOpen}
      presentationCompactAdaptation="popover"
      content={
        <div style={{ width: 260, height: 120 }}>
          <span>Only direct flights.</span>
        </div>
      }
    >
      <iOS.Button label="Filter" onPress={() => setOpen(true)} />
    </iOS.Popover>
  )
}
```

<PropsTable
  title="Props"
  source="generated/popoverTypes.ts#PopoverProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the popover shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "A native open or close request."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "arrowEdge",
      "type": "Edge",
      "description": "top, leading, bottom, or trailing. SwiftUI picks when unset."
    },
    {
      "name": "presentationCompactAdaptation",
      "type": "PresentationAdaptation",
      "default": "\"automatic\"",
      "description": "automatic, none, popover, sheet, or fullScreenCover on compact screens."
    },
    {
      "name": "content",
      "required": true,
      "type": "ReactNode",
      "description": "The popover body."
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
      "description": "The anchor."
    }
  ]}
/>

The popover sizes to its content. Give the content a fixed size and do not
give it `flex: 1`; a flexible child fills the provisional popover and has no
smaller size to fit.

## Alert

`Alert` shows a system alert with one button per action.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function DeleteTrip({ deleteTrip }: { deleteTrip: () => void }) {
  const [confirming, setConfirming] = useState(false)

  return (
    <>
      <iOS.Button label="Delete" onPress={() => setConfirming(true)} />
      <iOS.Alert
        isPresented={confirming}
        onIsPresentedChange={setConfirming}
        title="Delete trip?"
        message="This removes it from every device."
        actions={[
          { id: 'cancel', label: 'Cancel', role: 'cancel' },
          { id: 'delete', label: 'Delete', role: 'destructive' },
        ]}
        onAction={(id) => {
          if (id === 'delete') deleteTrip()
        }}
      />
    </>
  )
}
```

A `DialogAction` is `{ id, label, role }`, where `role` is a `ButtonRole`:
`'destructive'`, `'cancel'`, `'confirm'`, or `'close'`. Actions need string
ids and labels with unique ids.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#AlertProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the alert shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "The alert closed."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "onAction",
      "type": "(id: string, presenting: string) => void",
      "description": "A tapped action, with its id and presenting."
    },
    {
      "name": "title",
      "type": "string",
      "default": "\"\"",
      "description": "The alert title."
    },
    {
      "name": "message",
      "type": "string",
      "default": "\"\"",
      "description": "Text under the title."
    },
    {
      "name": "presenting",
      "type": "string",
      "description": "A value passed back to onAction, such as the item being deleted."
    },
    {
      "name": "actions",
      "required": true,
      "type": "readonly DialogAction[]",
      "description": "The buttons. At least one, with unique ids."
    }
  ]}
/>

## ConfirmationDialog

`ConfirmationDialog` shows an action sheet. It takes every `Alert` prop plus
`titleVisibility`.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function TripOptions({ remove }: { remove: () => void }) {
  const [open, setOpen] = useState(false)

  return (
    <>
      <iOS.Button label="Options" onPress={() => setOpen(true)} />
      <iOS.ConfirmationDialog
        isPresented={open}
        onIsPresentedChange={setOpen}
        title="Trip options"
        actions={[
          { id: 'remove', label: 'Remove', role: 'destructive' },
          { id: 'cancel', label: 'Cancel', role: 'cancel' },
        ]}
        onAction={(id) => {
          if (id === 'remove') remove()
        }}
      />
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ConfirmationDialogProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the dialog shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "The dialog closed."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "onAction",
      "type": "(id: string, presenting: string) => void",
      "description": "A tapped action, with its id and presenting."
    },
    {
      "name": "title",
      "type": "string",
      "default": "\"\"",
      "description": "The dialog title."
    },
    {
      "name": "message",
      "type": "string",
      "default": "\"\"",
      "description": "Text under the title."
    },
    {
      "name": "presenting",
      "type": "string",
      "description": "A value passed back to onAction."
    },
    {
      "name": "actions",
      "required": true,
      "type": "readonly DialogAction[]",
      "description": "The buttons. At least one, with unique ids."
    },
    {
      "name": "titleVisibility",
      "type": "Visibility",
      "default": "\"automatic\"",
      "description": "automatic, visible, or hidden."
    }
  ]}
/>

## QuickLook

`QuickLook` previews a document, or several, while `isPresented` is true.
Pass one `url` or a list of `items`. Each URL must start with `file://`,
`http://`, `https://`, or `data:image/`, and `initialIndex` must name an
item, or the view throws.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Itinerary({ url }: { url: string }) {
  const [open, setOpen] = useState(false)

  return (
    <>
      <iOS.Button label="Preview" onPress={() => setOpen(true)} />
      <iOS.QuickLook isPresented={open} onIsPresentedChange={setOpen} url={url} />
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#QuickLookProps"
  data={[
    {
      "name": "isPresented",
      "required": true,
      "type": "boolean",
      "description": "Whether the preview shows."
    },
    {
      "name": "onIsPresentedChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "The preview closed."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isPresented to reset it from outside."
    },
    {
      "name": "url",
      "type": "string",
      "description": "One document to preview. Pass this or items."
    },
    {
      "name": "items",
      "type": "readonly QuickLookItem[]",
      "default": "[]",
      "description": "Documents to page through, each { url, title?, sourceIdentifier? }."
    },
    {
      "name": "initialIndex",
      "type": "number",
      "default": "0",
      "description": "The item shown first."
    },
    {
      "name": "onIndexChange",
      "type": "(index: number) => void",
      "description": "The shown item changed."
    },
    {
      "name": "onError",
      "type": "(message: string) => void",
      "description": "The preview failed."
    }
  ]}
/>

## Menu

`Menu` renders its children as the trigger and opens a menu on tap. With
`primaryAction`, a tap runs the action and the menu opens on long press
instead. Items with toggles require `onValueChange`; items with pickers
require `onPickerChange`.

```tsx
import { iOS } from 'one/ios'

function TripMenu({ act }: { act: (id: string) => void }) {
  return (
    <iOS.Menu
      accessibilityLabel="Options"
      items={[
        { type: 'action', id: 'share', title: 'Share', systemImage: 'square.and.arrow.up' },
        { type: 'divider', id: 'sep' },
        { type: 'action', id: 'delete', title: 'Delete', role: 'destructive' },
      ]}
      onAction={act}
    >
      <iOS.Image systemName="ellipsis.circle" />
    </iOS.Menu>
  )
}
```

<PropsTable
  title="Props"
  source="generated/types.ts#MenuProps"
  data={[
    {
      "name": "items",
      "required": true,
      "type": "readonly MenuItem[]",
      "description": "The menu content. See below."
    },
    {
      "name": "onAction",
      "required": true,
      "type": "(id: string) => void",
      "description": "A tapped action item."
    },
    {
      "name": "primaryAction",
      "type": "() => void",
      "description": "Runs on tap; the menu then opens on long press."
    },
    {
      "name": "onValueChange",
      "type": "(id: string, value: boolean, sourceIndex: number) => void",
      "description": "A flipped toggle item. Required when items has toggles."
    },
    {
      "name": "onPickerChange",
      "type": "(id: string, value: string) => void",
      "description": "A picked option. Required when items has pickers."
    },
    {
      "name": "accessibilityLabel",
      "required": true,
      "type": "string",
      "description": "Names the trigger."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with new toggle or picker values to reset them from outside."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Blocks the tap and the long press."
    },
    {
      "name": "menuOrder",
      "type": "MenuOrder",
      "default": "\"automatic\"",
      "description": "automatic, priority, or fixed."
    },
    {
      "name": "menuActionDismissBehavior",
      "type": "MenuActionDismissBehavior",
      "default": "\"automatic\"",
      "description": "automatic, enabled, or disabled: whether a tap closes the menu."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The trigger."
    }
  ]}
/>

### Menu items

Each item has a `type`, and every id must be unique and nonempty. A `picker`
shows its options as a submenu with a checkmark on the selected one;
`selection` names one of its children's ids, and `onPickerChange` reports the
new one. A `toggle` carries one boolean per source in `values`: it shows on
when every source is true, mixed when some are, and off when none are, and a
tap flips every source, reporting each index through `onValueChange`.

<PropsTable
  title="Action"
  source="generated/types.ts#SwiftMenuAction"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'action'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Reported to onAction."
    },
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | ''",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "role",
      "type": "ButtonRole",
      "description": "destructive, cancel, confirm, or close."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the row and ignores taps."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the row."
    },
    {
      "name": "help",
      "type": "string",
      "description": "Hover help on platforms with a pointer."
    },
    {
      "name": "menuActionDismissBehavior",
      "type": "MenuActionDismissBehavior",
      "description": "Overrides the menu dismiss behavior for this row."
    }
  ]}
/>

<PropsTable
  title="Toggle"
  source="generated/types.ts#MenuToggle"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'toggle'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Reported to onValueChange."
    },
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | ''",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "values",
      "required": true,
      "type": "readonly boolean[]",
      "description": "One boolean per source."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the row and ignores taps."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the row."
    },
    {
      "name": "help",
      "type": "string",
      "description": "Hover help on platforms with a pointer."
    },
    {
      "name": "menuActionDismissBehavior",
      "type": "MenuActionDismissBehavior",
      "description": "Overrides the menu dismiss behavior for this row."
    }
  ]}
/>

<PropsTable
  title="Picker"
  source="generated/types.ts#MenuPicker"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'picker'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Reported to onPickerChange."
    },
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | ''",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "selection",
      "required": true,
      "type": "string",
      "description": "The selected child id."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the row and ignores taps."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the row."
    },
    {
      "name": "help",
      "type": "string",
      "description": "Hover help on platforms with a pointer."
    },
    {
      "name": "children",
      "required": true,
      "type": "readonly SwiftMenuAction[]",
      "description": "The options, as action items."
    }
  ]}
/>

<PropsTable
  title="Submenu"
  source="generated/types.ts#MenuSubmenu"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'submenu'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Unique and nonempty."
    },
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The row title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | ''",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the row and ignores taps."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the row."
    },
    {
      "name": "help",
      "type": "string",
      "description": "Hover help on platforms with a pointer."
    },
    {
      "name": "menuOrder",
      "type": "MenuOrder",
      "description": "automatic, priority, or fixed."
    },
    {
      "name": "menuActionDismissBehavior",
      "type": "MenuActionDismissBehavior",
      "description": "Overrides the menu dismiss behavior for this row."
    },
    {
      "name": "children",
      "required": true,
      "type": "readonly MenuItem[]",
      "description": "The submenu rows."
    }
  ]}
/>

<PropsTable
  title="Section"
  source="generated/types.ts#MenuSection"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'section'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Unique and nonempty."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The section title."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the section."
    },
    {
      "name": "children",
      "required": true,
      "type": "readonly MenuItem[]",
      "description": "The section rows."
    }
  ]}
/>

<PropsTable
  title="Control group"
  source="generated/types.ts#MenuControlGroup"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'controlGroup'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Unique and nonempty."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The group title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | ''",
      "description": "An SF Symbol before the title."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the group and ignores taps."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Hides the group."
    },
    {
      "name": "controlGroupStyle",
      "type": "ControlGroupStyle",
      "description": "palette, automatic, navigation, menu, or compactMenu."
    },
    {
      "name": "children",
      "required": true,
      "type": "readonly MenuItem[]",
      "description": "The group rows."
    }
  ]}
/>

<PropsTable
  title="Divider"
  source="generated/types.ts#MenuDivider"
  data={[
    {
      "name": "type",
      "required": true,
      "type": "'divider'",
      "description": "This item kind."
    },
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Unique and nonempty."
    }
  ]}
/>

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function SizeMenu() {
  const [size, setSize] = useState('small')

  return (
    <iOS.Menu
      accessibilityLabel="Size"
      items={[
        {
          type: 'picker',
          id: 'size',
          title: 'Size',
          selection: size,
          children: [
            { type: 'action', id: 'small', title: 'Small' },
            { type: 'action', id: 'large', title: 'Large' },
          ],
        },
      ]}
      onAction={() => {}}
      onPickerChange={(_id, value) => setSize(value)}
    >
      <span>Choose size</span>
    </iOS.Menu>
  )
}
```

The state update accepts the native pick, moving the checkmark to match.

## ContextMenu

`ContextMenu` takes the same props as `Menu`, without `primaryAction`, and
opens on long press. Its `accessibilityLabel` is optional and the trigger
keeps its own touches.

```tsx
import { iOS } from 'one/ios'

function TripRow({ act }: { act: (id: string) => void }) {
  return (
    <iOS.ContextMenu
      items={[
        { type: 'action', id: 'share', title: 'Share' },
        { type: 'action', id: 'delete', title: 'Delete', role: 'destructive' },
      ]}
      onAction={act}
    >
      <span>Lisbon, Oct 14</span>
    </iOS.ContextMenu>
  )
}
```

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | System sheets | Throws | Throws |
| Detents | Native stops | None | None |
| Menus | UIKit menus | None | None |

## Limits and gotchas

- **Declining a close leaves the flag true.** A swipe-to-dismiss only proposes;
  the presentation stays until `isPresented` goes false.
- **Sheet detents are strict.** At least one is required, each must be unique,
  and the selected and interaction detents must be members of
  `presentationDetents`.
- **Menus need their callbacks.** Items with toggles throw without
  `onValueChange`; items with pickers throw without `onPickerChange`.
