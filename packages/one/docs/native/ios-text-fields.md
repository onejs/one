---
title: iOS Text and Fields
description: SwiftUI Text, Label, TextField, SecureField, and TextEditor under one/ios
---

<NativeHero
  src="/native/ios-text.webp"
  alt="one/ios TextField, SecureField, and TextEditor in a native SwiftUI form"
/>

`one/ios` text display and entry are SwiftUI's own views: `Text`, `Label`,
`TextField`, `SecureField`, and `TextEditor`, with each field's state kept
in a native model. The fields take a plain string or a `NativeState`
handle, and focus is controlled through props. Keyboard,
autocapitalization, AutoFill, and style options are SwiftUI modifiers set
through `swiftStyle`.

Use these when a screen is iOS only and should feel like the system: form
labels, field styles, and the native return key. For a field that also
runs on Android and web, use [UI.TextInput](text-input.md).

## Usage

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

export function SignIn({ signIn }: { signIn: () => void }) {
  const email = useNativeState('')
  const password = useNativeState('')

  return (
    <iOS.Form style={{ flex: 1 }}>
      <iOS.Section>
        <iOS.TextField
          label="Email"
          prompt="you@example.com"
          text={email}
          onTextChange={(value) => email.set(value)}
          swiftStyle={{
            keyboardType: 'emailAddress',
            textContentType: 'username',
            textInputAutocapitalization: 'never',
            submitLabel: 'next',
          }}
        />
        <iOS.SecureField
          label="Password"
          prompt="Password"
          text={password}
          onTextChange={(value) => password.set(value)}
          swiftStyle={{ textContentType: 'password', submitLabel: 'go' }}
          onSubmit={signIn}
        />
      </iOS.Section>
    </iOS.Form>
  )
}
```

Each field binds to a handle: typing updates the handle and re-renders the
component with the new value. The `username` and `password` content
types mark the pair as a login form for AutoFill.

Every view on this page also accepts `accessibilityLabel`,
`accessibilityHint`, `accessibilityValue`, `testID`, `style`, `onLayout`, and
`swiftStyle`.

## How it works

The text lives in the native field's model, which keeps the value plus an
event count and a revision. Each keystroke bumps the count and reports the new
text; JavaScript writes it into the bound handle, calls the change handler, and
acknowledges the event. Writes through the handle converge silently with no
echo back. Passing a new `text` with an increased `revision` resets the field
from the outside; without the bump, an unacknowledged native edit wins.

Focus is a second controlled value with its own revision: set `focused`
to move focus in or out, and hear focus changes through `onFocusChange`.
`axis` and the `swiftStyle` modifiers take SwiftUI names checked against the
device's iOS version.

## TextField

`TextField` is a single line field, or a growing multi-line field with
`axis="vertical"`, which SwiftUI expands as text wraps.

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

function Nickname() {
  const name = useNativeState('')

  return (
    <iOS.TextField
      label="Nickname"
      prompt="Ada"
      text={name}
      onTextChange={(value) => name.set(value)}
      swiftStyle={{ textFieldStyle: 'roundedBorder' }}
    />
  )
}
```

For a multiline field that grows from one to five lines, use the range overload:

```tsx
<iOS.TextField
  label="Message"
  text={message}
  onTextChange={(value) => message.set(value)}
  axis="vertical"
  swiftStyle={{ lineLimitWithClosedRange: { limit: { lower: 1, upper: 5 } } }}
/>
```

Here `message` is a string handle from `useNativeState`. Range bounds are
integers with `lower <= upper`. For a single maximum, use the
`lineLimitWithOptionalInt: 5` modifier.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#TextFieldProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string | NativeState<string>",
      "description": "The text. A NativeState handle from useNativeState keeps keystrokes off the React render."
    },
    {
      "name": "onTextChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native edit, with the new text."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new text to reset it from outside."
    },
    {
      "name": "focused",
      "type": "boolean",
      "description": "Whether the field has focus. Controlled like text."
    },
    {
      "name": "onFocusChange",
      "type": "(focused: boolean) => void",
      "description": "Focus moved in or out."
    },
    {
      "name": "focusRevision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new focused to apply it from outside."
    },
    {
      "name": "onSubmit",
      "type": "() => void",
      "description": "Return was pressed."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The accessibility label."
    },
    {
      "name": "prompt",
      "type": "string",
      "default": "\"\"",
      "description": "The placeholder."
    },
    {
      "name": "axis",
      "type": "Axis",
      "default": "\"horizontal\"",
      "description": "vertical grows the field to more lines as text wraps."
    }
  ]}
/>

`textFieldStyle`, `submitLabel`, `textInputAutocapitalization`,
`autocorrectionDisabled`, `keyboardType`, `textContentType`, and `disabled` are
SwiftUI modifiers set through `swiftStyle`. `keyboardType` and `textContentType`
take SwiftUI's case names, such as `URL` or `oneTimeCode`, and a
`textContentType` of `null` means none.

## SecureField

`SecureField` obscures its input for passwords. It takes the same props as
`TextField` except `axis`.

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

function Password({ signIn }: { signIn: () => void }) {
  const password = useNativeState('')

  return (
    <iOS.SecureField
      label="Password"
      prompt="Password"
      text={password}
      onTextChange={(value) => password.set(value)}
      swiftStyle={{ textContentType: 'password', submitLabel: 'go' }}
      onSubmit={signIn}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#SecureFieldProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string | NativeState<string>",
      "description": "The text. A NativeState handle from useNativeState keeps keystrokes off the React render."
    },
    {
      "name": "onTextChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native edit, with the new text."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new text to reset it from outside."
    },
    {
      "name": "focused",
      "type": "boolean",
      "description": "Whether the field has focus. Controlled like text."
    },
    {
      "name": "onFocusChange",
      "type": "(focused: boolean) => void",
      "description": "Focus moved in or out."
    },
    {
      "name": "focusRevision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new focused to apply it from outside."
    },
    {
      "name": "onSubmit",
      "type": "() => void",
      "description": "Return was pressed."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The accessibility label."
    },
    {
      "name": "prompt",
      "type": "string",
      "default": "\"\"",
      "description": "The placeholder."
    }
  ]}
/>

SecureField takes the same `swiftStyle` modifiers as `TextField`.

## TextEditor

`TextEditor` is SwiftUI's multi-line editor. Return inserts a newline, and the
editor fills the box it is given, so give it a height. SwiftUI's editor has no
label, placeholder, style, or submit; name it with `accessibilityLabel`.

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

function Notes() {
  const notes = useNativeState('')

  return (
    <iOS.TextEditor
      text={notes}
      onTextChange={(value) => notes.set(value)}
      accessibilityLabel="Notes"
      style={{ height: 160 }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#TextEditorProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string | NativeState<string>",
      "description": "The text. A NativeState handle from useNativeState keeps keystrokes off the React render."
    },
    {
      "name": "onTextChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native edit, with the new text."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new text to reset it from outside."
    },
    {
      "name": "focused",
      "type": "boolean",
      "description": "Whether the field has focus. Controlled like text."
    },
    {
      "name": "onFocusChange",
      "type": "(focused: boolean) => void",
      "description": "Focus moved in or out."
    },
    {
      "name": "focusRevision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new focused to apply it from outside."
    }
  ]}
/>

`textInputAutocapitalization`, `autocorrectionDisabled`, `keyboardType`,
`textContentType`, and `disabled` are SwiftUI modifiers set through
`swiftStyle`.

## Text

`Text` renders one string.

```tsx
import { iOS } from 'one/ios'

function Greeting({ name }: { name: string }) {
  return <iOS.Text text={`Hello, ${name}`} />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#TextProps"
  data={[
    {
      "name": "text",
      "type": "string",
      "description": "The string to show."
    }
  ]}
/>

## Label

`Label` renders a title with an SF Symbol.

```tsx
import { iOS } from 'one/ios'

function Favorite() {
  return <iOS.Label label="Favorites" systemImage="star" />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#LabelProps"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "description": "An SF Symbol before the title."
    }
  ]}
/>

Disable a label with `swiftStyle={{ disabled: true }}`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI fields | Throws | Throws |
| Keyboard | `swiftStyle` | None | None |
| AutoFill | `swiftStyle` | None | None |

## Limits and gotchas

- **Reset text with a revision bump.** A new `text` alone loses to an
  unacknowledged native edit; increase `revision` with it to reset the field
  from the outside. Revisions must be nonnegative Int32 values.
- **Pick one focus owner.** Setting both `focused` and `swiftStyle.focused`
  throws; use one or the other.
- **Style names are checked.** Unknown SwiftUI names throw, as do styles that
  need a newer iOS than the device runs.
- **SecureField is one line.** SwiftUI's `SecureField` takes no axis, so it has
  no multi-line mode.
