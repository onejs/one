---
title: "Form controls"
description: "Cross-platform buttons, text fields, date pickers, toggles, switches, sliders, radio groups, form validation, and progress indicators on UI."
---

The form and action controls under `one/ui` share one prop API on every platform. On the web they render accessible HTML. On iOS, `Switch`, `Slider`, `Toggle`, `Input`, `TextArea`, `DateField`, `Progress` and `Spinner` are the system's own controls. On Android, `Switch`, `Slider`, `Toggle`, `Progress` and `Spinner` use Material 3 controls, and text selection uses the native floating `ActionMode` (`Copy`, `Select All`, `Share`). The rest render the same HTML through One's native renderer.

<DocExample name="buttons-inputs" />

## Controls

| Control | Parts | Purpose |
| --- | --- | --- |
| `UI.Button` | — | A button with keyboard and focus handling. |
| `UI.CommandButton` | — | A button that runs a command from `routes/_commands.ts`, takes its label when it has no children, and is disabled while the command is. |
| `UI.Input`, `UI.TextArea` | — | Single- and multi-line text fields (`value`, `onValueChange`). |
| `UI.DateField` | — | A date, time or date-and-time field (`type`), with the system picker on iOS. |
| `UI.Checkbox` | `Root`, `Indicator` | Checked, unchecked or indeterminate. |
| `UI.Switch` | `Root`, `Thumb` | An on/off switch (`checked`, `onCheckedChange`). |
| `UI.RadioGroup`, `UI.Radio` | `Radio.Root`, `Radio.Indicator` | One choice from a group; arrow keys move between options. |
| `UI.Slider` | `Root`, `Control`, `Track`, `Indicator`, `Thumb`, `Value` | One value, or a range when `value` is an array. |
| `UI.Toggle`, `UI.ToggleGroup` | — | A pressed/unpressed button, and a group of them that allows one or, with `multiple`, several. |
| `UI.Field`, `UI.Fieldset`, `UI.Form` | `Field.{Root,Label,Description,Error}`, `Fieldset.{Root,Legend}`, `Form.{Root,Submit}` | Labels, descriptions, validation errors and submission. |
| `UI.Group` | `Root`, `Item` | Controls in a row or column with joined edges, such as a segmented button. |
| `UI.Progress`, `UI.Spinner` | `Progress.{Root,Track,Indicator,Label,Value}` | A progress bar, and an indeterminate spinner. |

## Inspecting a TextArea paste

Use `onPasteItems` to inspect a paste before the editor changes its selection. This example lets ordinary text paste normally and takes over the whole paste when it contains an attachment.

```tsx
import { TextArea, type TextAreaPasteItem } from 'one/ui'

function Composer({ receive }: { receive: (items: readonly TextAreaPasteItem[]) => void }) {
  return (
    <TextArea
      onPasteItems={(event) => {
        if (event.items.some((item) => item.kind !== 'text')) {
          event.preventDefault()
          receive(event.items)
        }
      }}
    />
  )
}
```

Call `preventDefault()` before returning or awaiting anything. It cancels the entire default action, including macOS file forwarding. Returning normally preserves the editor's selection replacement, length limits and change handling. Check `event.defaultPrevented` to see whether the action was canceled. On web an existing `onPaste` runs first.

`TextAreaPasteEvent.items` follows the order the host exposes. A text item has `kind: 'text'` and `text`. An image or file has `kind: 'image' | 'file'`, a MIME `type`, and either a browser `file` or a native `url`. Use `'file' in item` after excluding text. Treat URLs and file contents as untrusted. Access to a URI can expire.

| Host | What the handler receives |
| --- | --- |
| Web | Browser paste events expose plain text and available files. Without an item list, text precedes files. One's Paste menu reads one representation per item, preferring plain text, then images, then other binary data. Multiple text items insert with newline separators. Clipboard permissions or browser support can limit the menu to text or prevent the read. |
| macOS | AppKit paste and paste as plain text inspect each pasteboard entry, preferring file URLs, then strings, then PNG or TIFF data URLs. A file URL has type `text/uri-list` even for an image file. Encoding large images can delay paste. |
| Android | Paste and paste as plain text inspect ClipData in order. A URI takes precedence over text in the same entry. Unknown MIME types appear as `application/octet-stream`. |
| iOS, Linux and Windows | The handler is unavailable. The system editor retains its usual behavior. |

Keyboard, menu and accessibility requests that invoke these paste actions share the same handler. Direct text replacement, including some keyboard clipboard panels and accessibility value changes, can bypass paste. Hosts may merge entries or omit unsupported formats, so the list can be empty. This hook cannot enforce a content policy across all edits.

Native support requires rebuilding the macOS or Android host and runtime from the matching source. Previously released binaries lack the callback.

## A form

`Form`, `Field`, `Input`, `Switch`, `Slider` and `Button` compose so labels, descriptions and errors reach screen readers. Submitting validates every field and focuses the first invalid one; when all pass, `onFormSubmit` receives the values by field name.

```tsx fileName=components/ProfileForm.tsx
import { One } from 'one'
import * as UI from 'one/ui'
import { useState } from 'react'

export function ProfileForm() {
  const [name, setName] = useState('')
  const [notify, setNotify] = useState(true)
  const [volume, setVolume] = useState(65)

  return (
    <UI.Form.Root
      onFormSubmit={() => {
        One.Haptics.notification('success')
      }}
      style={{ display: 'flex', flexDirection: 'column', gap: 16 }}
    >
      <UI.Field.Root name="name">
        <UI.Field.Label>Display name</UI.Field.Label>
        <UI.Input
          value={name}
          onValueChange={(next) => setName(next)}
          placeholder="Alex Rivera"
        />
        <UI.Field.Description>Shown on shared comments.</UI.Field.Description>
        <UI.Field.Error />
      </UI.Field.Root>

      <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'space-between' }}>
        <span>Push notifications</span>
        <UI.Switch.Root checked={notify} onCheckedChange={setNotify}>
          <UI.Switch.Thumb />
        </UI.Switch.Root>
      </div>

      <UI.Slider.Root value={volume} onValueChange={setVolume} min={0} max={100}>
        <UI.Slider.Control>
          <UI.Slider.Track>
            <UI.Slider.Indicator />
            <UI.Slider.Thumb />
          </UI.Slider.Track>
        </UI.Slider.Control>
        <UI.Slider.Value />
      </UI.Slider.Root>

      <UI.Form.Submit>Save settings</UI.Form.Submit>
    </UI.Form.Root>
  )
}
```

## Checkbox and RadioGroup

```tsx fileName=components/FilterBar.tsx
import * as UI from 'one/ui'
import { useState } from 'react'

export function FilterBar() {
  const [theme, setTheme] = useState('system')
  const [agreed, setAgreed] = useState(false)

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      <UI.RadioGroup value={theme} onValueChange={setTheme}>
        {(['system', 'light', 'dark'] as const).map((option) => (
          <label key={option} style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
            <UI.Radio.Root value={option}>
              <UI.Radio.Indicator />
            </UI.Radio.Root>
            <span>{option}</span>
          </label>
        ))}
      </UI.RadioGroup>

      <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
        <UI.Checkbox.Root checked={agreed} onCheckedChange={setAgreed}>
          <UI.Checkbox.Indicator>✓</UI.Checkbox.Indicator>
        </UI.Checkbox.Root>
        <span>Send release notes</span>
      </label>
    </div>
  )
}
```

## Progress and Spinner

`UI.Progress` shows how far a task has got; a `value` of `null` makes it indeterminate. `UI.Spinner` shows that something is loading. It is SwiftUI's `ProgressView` on iOS and Android's `ProgressBar`, in `regular` or `large` size:

```tsx fileName=components/UploadStatus.tsx
import * as UI from 'one/ui'

export function UploadStatus({ percent }: { percent: number }) {
  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 12 }}>
      <UI.Progress.Root value={percent} max={100}>
        <UI.Progress.Label>Uploading archive</UI.Progress.Label>
        <UI.Progress.Track>
          <UI.Progress.Indicator />
        </UI.Progress.Track>
        <UI.Progress.Value />
      </UI.Progress.Root>
      <UI.Spinner size="regular" />
    </div>
  )
}
```

## Related

- [Dialog](ui-dialog.md)
- [Sheet](ui-sheet.md)
- [Menu](ui-menu.md)
- [Popover, Tooltip, and Toast](ui-popover.md)
- [VirtualList](ui-virtual-list.md)
- [Tabs, Presence, and Glass](ui-disclosure.md)
- [App model and One UI](app-model.md)
