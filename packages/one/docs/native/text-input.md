---
title: Text Input
description: One text field for iOS and web, drawn by each platform's own control
---

`UI.TextInput` is a text field for screens shared between iOS and web. It
renders the platform's own control: a SwiftUI `TextField` on iOS and an
`<input>` or `<textarea>` on web, so you get native editing, AutoFill,
keyboards and accessibility with one set of props. Android, macOS and Linux
have no implementation: `UI.TextInput` is missing there. On Android use
[`UI.Input`](../ui-controls.md).

For SwiftUI field styles and form labels, use
[iOS.TextField](ios-text-fields.md#textfield) directly; on Android,
[Android.TextField](android-compose.md#textfield) draws a Material field.

## Usage

```tsx
import { useNativeState } from 'one'
import * as UI from 'one/ui'

function NameField() {
  const name = useNativeState('')

  return <UI.TextInput value={name} placeholder="Name" />
}
```

`value` takes a handle from `useNativeState`, not a string. Read the text with
`name.value` and replace it with `name.set(text)`. Leave `value` out and pass
`defaultValue` for a field you only read on submit.

## How it works

The text lives in native memory, not in React state. `useNativeState` creates
an entry in One's native registry and returns a handle that carries its id.
The field binds to that entry by id, and so does any other view you pass the
same handle to.

When the user types, the native field shows the character and writes the entry
first. Then it sends an event to JavaScript, which calls `onChange` and
re-renders the component that owns the handle. Typing never waits for
JavaScript, so a busy JS thread cannot drop characters or move the caret.

When your code calls `name.set(text)`, the write is synchronous. On iOS it runs
on the main thread and returns once SwiftUI has the new text, so the field is
already updated on the next line of your code.

On iOS the field fills its parent's width and sizes its own height: the
SwiftUI view measures itself and reports its height to layout. A
`multiline` field grows a line at a time. Give it a `height` in `style` to make
it scroll inside a fixed box instead. On web it is a plain `<input>` or
`<textarea>`, sized by `style` like any element.

## API reference

<PropsTable
  title="Value and events"
  source="universal/TextInput/textInputTypes.ts#TextInputProps"
  data={[
    {
      "name": "value",
      "type": "NativeState<string>",
      "description": "The text, as a handle from useNativeState. Typing writes it directly."
    },
    {
      "name": "defaultValue",
      "type": "string",
      "description": "The starting text when value is left out. Read once, at mount."
    },
    {
      "name": "onChange",
      "type": "(event: TextInputChangeEvent) => void",
      "description": "The user edited the text, read from event.target.value. Writes from your code do not call it."
    },
    {
      "name": "onSubmit",
      "type": "(text: string) => void",
      "description": "The return key was pressed, with the current text."
    },
    {
      "name": "onFocus",
      "type": "() => void",
      "description": "The field gained focus."
    },
    {
      "name": "onBlur",
      "type": "() => void",
      "description": "The field lost focus."
    }
  ]}
/>

<PropsTable
  title="Behavior"
  source="universal/TextInput/textInputTypes.ts#TextInputProps"
  data={[
    {
      "name": "placeholder",
      "type": "string",
      "description": "Shown while the field is empty."
    },
    {
      "name": "autoFocus",
      "type": "boolean",
      "description": "Focus the field when it mounts."
    },
    {
      "name": "readOnly",
      "type": "boolean",
      "description": "true stops editing."
    },
    {
      "name": "multiline",
      "type": "boolean",
      "description": "Allow line breaks. The field grows unless style sets a height."
    },
    {
      "name": "maxLength",
      "type": "number",
      "description": "The most characters the field keeps."
    },
    {
      "name": "type",
      "type": "\"text\" | \"password\"",
      "description": "password hides the text."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Size, margin, and position of the field."
    }
  ]}
/>

<PropsTable
  title="Keyboard"
  source="universal/TextInput/textInputTypes.ts#TextInputProps"
  data={[
    {
      "name": "inputMode",
      "type": "\"decimal\" | \"email\" | \"none\" | \"numeric\" | \"search\" | \"tel\" | \"text\" | \"url\"",
      "description": "Which keyboard opens."
    },
    {
      "name": "enterKeyHint",
      "type": "\"enter\" | \"done\" | \"go\" | \"next\" | \"previous\" | \"search\" | \"send\"",
      "description": "The title of the return key."
    },
    {
      "name": "autoCapitalize",
      "type": "\"none\" | \"sentences\" | \"words\" | \"characters\"",
      "description": "When the keyboard turns on shift. Defaults to `sentences`, except for email, URL and password fields."
    },
    {
      "name": "autoCorrect",
      "type": "boolean",
      "description": "false turns off autocorrection."
    },
    {
      "name": "autoComplete",
      "type": "string",
      "description": "An HTML autocomplete token, such as email or one-time-code. iOS and web."
    },
    {
      "name": "textAlign",
      "type": "\"auto\" | \"left\" | \"right\" | \"center\" | \"justify\"",
      "description": "Horizontal text alignment. Web only; iOS ignores it."
    }
  ]}
/>

These props apply on web. iOS accepts and ignores them, so shared code can
pass them freely.

<PropsTable
  title="Web only"
  source="universal/TextInput/textInputTypes.ts#TextInputProps"
  data={[
    {
      "name": "rows",
      "type": "number",
      "description": "Visible rows of a multiline field."
    },
    {
      "name": "onContentSizeChange",
      "type": "(size: { width: number; height: number }) => void",
      "description": "The scroll size of the text changed."
    },
    {
      "name": "onSelectionChange",
      "type": "(selection: { start: number; end: number }) => void",
      "description": "The user moved the selection."
    },
    {
      "name": "selection",
      "type": "NativeState<TextInputSelection>",
      "description": "The selection, as a handle you can read and set."
    },
    {
      "name": "selectTextOnFocus",
      "type": "boolean",
      "description": "Select all the text on focus."
    },
    {
      "name": "selectionColor",
      "type": "ColorValue",
      "description": "Selection highlight, and caret when cursorColor is unset."
    },
    {
      "name": "selectionHandleColor",
      "type": "ColorValue",
      "description": "Accepted for React Native parity."
    },
    {
      "name": "cursorColor",
      "type": "ColorValue",
      "description": "Caret color."
    },
    {
      "name": "caretHidden",
      "type": "boolean",
      "description": "Hide the caret."
    },
    {
      "name": "textStyle",
      "type": "StyleProp<TextStyle>",
      "description": "Font, size, and color of the text."
    },
    {
      "name": "underlineColorAndroid",
      "type": "ColorValue",
      "description": "Accepted for React Native parity; ignored everywhere."
    }
  ]}
/>

The field also takes `View` props such as `id`, `data-testid`, and
`aria-label`.

<PropsTable
  title="Ref"
  source="universal/TextInput/textInputTypes.ts#TextInputRef"
  data={[
    {
      "name": "focus",
      "type": "() => void",
      "description": "Focus the field. Does nothing when it is read-only."
    },
    {
      "name": "blur",
      "type": "() => void",
      "description": "Remove focus and close the keyboard."
    },
    {
      "name": "clear",
      "type": "() => void",
      "description": "Set the text to an empty string."
    },
    {
      "name": "isFocused",
      "type": "() => boolean",
      "description": "Whether the field has focus right now."
    },
    {
      "name": "setSelection",
      "type": "(start: number, end?: number) => Promise<void>",
      "description": "Select a range. Web only; native logs a warning."
    }
  ]}
/>

## Platform differences

The return key row covers single line fields.

| | iOS | Web |
| --- | --- | --- |
| Control | SwiftUI `TextField` or `SecureField` | `<input>` or `<textarea>` |
| Default look | Plain text, no border | Gray border, 8px padding |
| Return key | Always submits | Submits, then blurs |
| Max length | Trims after typing | `maxlength` attribute |
| AutoFill hint | Content type | `autocomplete` attribute |
| Text alignment | Ignored | Applied |
| Set selection | Logs a warning | Applied |

## Limits and gotchas

- **Text styling is web only.** `style` sizes and places the field on every
  platform, but font, size, and color of the text come from the platform
  default on iOS. `textStyle` applies only on web.
- **Writes from code are silent.** `name.set()` and `ref.clear()` update the
  field without calling `onChange`, which reports only what the user typed.
- **iOS trims `maxLength` after the fact.** The SwiftUI field has no length
  limit of its own, so an extra character can show for a frame before One
  writes the trimmed text back.
- **A secure field is one line on iOS.** SwiftUI's `SecureField` has no
  vertical axis, so `multiline` has no effect with `type="password"`.
- **`defaultValue` is read once.** Changing it later does nothing. Pass a
  handle as `value` and call `set` to change the text from code.

## Examples

### Send a message and clear the field

```tsx
import { useNativeState } from 'one'
import * as UI from 'one/ui'

function Composer({ onSend }: { onSend: (text: string) => void }) {
  const draft = useNativeState('')

  return (
    <UI.TextInput
      value={draft}
      placeholder="Message"
      enterKeyHint="send"
      onSubmit={(text) => {
        if (!text.trim()) return
        onSend(text)
        draft.set('')
      }}
    />
  )
}
```

The handler receives the submitted text, so it needs no read of `draft`.
`draft.set('')` empties the field at once, on every platform.

### Sign in with AutoFill

```tsx
import { useNativeState } from 'one'
import * as UI from 'one/ui'

function SignIn({ signIn }: { signIn: () => void }) {
  const email = useNativeState('')
  const password = useNativeState('')

  return (
    <>
      <UI.TextInput
        value={email}
        placeholder="Email"
        inputMode="email"
        autoCapitalize="none"
        autoComplete="username"
      />
      <UI.TextInput
        value={password}
        placeholder="Password"
        type="password"
        autoComplete="current-password"
        enterKeyHint="go"
        onSubmit={signIn}
      />
    </>
  )
}
```

On iOS, `username` and `current-password` set each field's AutoFill content
type, marking the pair as a login form. Web passes the tokens to the
`autocomplete` attribute.

### Show a live character count

```tsx
import { useNativeState } from 'one'
import * as UI from 'one/ui'

function Bio() {
  const bio = useNativeState('')

  return (
    <>
      <UI.TextInput value={bio} multiline maxLength={160} style={{ height: 120 }} />
      <span>{bio.value.length} / 160</span>
    </>
  )
}
```

The component that calls `useNativeState` subscribes to the handle, so it
re-renders after each keystroke and `bio.value` is always current.

### Focus a field from a button

```tsx
import { useRef, type ComponentRef } from 'react'
import * as UI from 'one/ui'

function Search() {
  const input = useRef<ComponentRef<typeof UI.TextInput>>(null)

  return (
    <>
      <UI.TextInput ref={input} placeholder="Search" enterKeyHint="search" />
      <button type="button" onClick={() => input.current?.focus()}>Search</button>
    </>
  )
}
```

`onFocus` runs as soon as `focus()` is called, once per change, without
waiting for the native field to confirm.
