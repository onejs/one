---
title: iOS Buttons and Toggles
description: SwiftUI buttons, toggles, sliders, and system action buttons under one/ios
---

<NativeHero
  src="/native/ios-actions.webp"
  alt="one/ios Toggle, Slider, Stepper, and Button in a native SwiftUI form"
/>

`one/ios` pressable and value controls are SwiftUI's own: `Button`, `Toggle`,
`Slider`, `Stepper`, and the system buttons `PasteButton`, `ShareLink`,
`SignInWithAppleButton`, `PayWithApplePayButton`, `AddPassToWalletButton`,
`EditButton`, `RenameButton`, `LocationButton`, and `ShortcutsLink`. The value
controls are controlled, with a value, a change callback, and a `revision` for
resets from the outside; the system buttons wrap Apple flows such as sign in,
share, and paste.

Use these when a control should look and behave like the system's, from a
form switch to an Apple Pay button. They are iOS only, so keep them in an
iOS branch or an `.ios.tsx` file.

## Usage

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

export function SoundSettings({ save }: { save: () => void }) {
  const [muted, setMuted] = useState(false)
  const [volume, setVolume] = useState(50)

  return (
    <iOS.Form style={{ flex: 1 }}>
      <iOS.Section title="Sound">
        <iOS.Toggle label="Mute" isOn={muted} onIsOnChange={setMuted} />
        <iOS.Slider
          label="Volume"
          value={volume}
          onValueChange={setVolume}
          minimumValueImage="speaker.fill"
          maximumValueImage="speaker.wave.3.fill"
        />
        <iOS.Button label="Save" systemImage="checkmark" onPress={save} />
      </iOS.Section>
    </iOS.Form>
  )
}
```

React state controls the toggle and slider: each native edit reports its
value, and the state update moves the control to match. To reset a
controlled value from outside, set the new value and increase `revision` in the
same render.

Every control on this page also accepts `accessibilityLabel`,
`accessibilityHint`, `accessibilityValue`, `testID`, `style`, `onLayout`, and
`swiftStyle`. Set `swiftStyle={{ disabled: true }}` to dim a control and block
its input. Styles such as `buttonStyle` and `toggleStyle` are SwiftUI modifiers
set the same way.

## How it works

Value controls keep their state in a native model with an event count and a
revision. A flip, drag, or step bumps the count and reports the new value;
JavaScript calls the change handler and acknowledges the event. A `NativeState`
handle binds by id, so every bound view converges on the same value without a
React render, and writes through the handle stay silent. Raising `revision`
with a new value resets the control from the outside.

Buttons report taps and take no value. Styles, set through `swiftStyle`,
and roles use SwiftUI names checked against the device's iOS version;
symbols use SF Symbol names.

The system buttons render Apple's own controls with their system artwork
and behavior: the paste button pastes strings, the share link opens the share
sheet, and the location button carries CoreLocation's one-time authorization.

## Button

`Button` runs `onPress` when tapped. It takes either a label or children,
never both, and needs at least a `label`, a `systemImage`, or children.

```tsx
import { iOS } from 'one/ios'

function SaveButton({ save }: { save: () => void }) {
  return (
    <iOS.Button
      label="Save"
      systemImage="checkmark"
      swiftStyle={{ buttonStyle: 'borderedProminent' }}
      onPress={save}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/containerTypes.ts#ButtonProps"
  data={[
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Runs when tapped."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "The title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "An SF Symbol shown with the title."
    },
    {
      "name": "buttonRole",
      "type": "ButtonRole | \"\"",
      "default": "\"\"",
      "description": "destructive, cancel, confirm, or close."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Custom content in place of label and systemImage."
    }
  ]}
/>

`buttonStyle` and `disabled` are SwiftUI modifiers set through `swiftStyle`.
`buttonStyle` is `automatic`, `glass`, `glassProminent`, `borderless`, `plain`,
`bordered`, or `borderedProminent`. Use `swiftStyle={{ controlSize: 'extraLarge' }}`
to apply SwiftUI's `.controlSize(_:)` to a standalone button.

## Toggle

`Toggle` is a labeled switch.

```tsx
import { useNativeState } from 'one'
import { iOS } from 'one/ios'

function MuteSwitch() {
  const muted = useNativeState(false)

  return (
    <iOS.Toggle
      label="Mute"
      isOn={muted}
      onIsOnChange={(value) => muted.set(value)}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ToggleProps"
  data={[
    {
      "name": "isOn",
      "required": true,
      "type": "boolean | NativeState<boolean>",
      "description": "Whether the switch is on, or a useNativeState handle."
    },
    {
      "name": "onIsOnChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "A native flip, with the new value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isOn to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "description": "The text before the switch."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "description": "An SF Symbol before the label."
    }
  ]}
/>

`toggleStyle` and `disabled` are SwiftUI modifiers set through `swiftStyle`.
`toggleStyle` is `automatic`, `switch`, or `button`.

## Slider

`Slider` picks a number in a range. The value must lie within the range, the
minimum must be below the maximum, every number must be finite, and the step
must be above zero, or the slider throws during render.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Volume() {
  const [volume, setVolume] = useState(50)

  return (
    <iOS.Slider
      label="Volume"
      value={volume}
      onValueChange={setVolume}
      in={[0, 100]}
      step={5}
      minimumValueImage="speaker.fill"
      maximumValueImage="speaker.wave.3.fill"
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#SliderProps"
  data={[
    {
      "name": "value",
      "required": true,
      "type": "number | NativeState<number>",
      "description": "The current value, or a native state handle that withAnimation can animate."
    },
    {
      "name": "onValueChange",
      "required": true,
      "type": "(value: number) => void",
      "description": "A native drag, with the new value."
    },
    {
      "name": "onEditingChanged",
      "type": "(editing: boolean) => void",
      "description": "Receives true when editing begins and false when editing ends."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "description": "Read by VoiceOver. A form row does not draw it."
    },
    {
      "name": "in",
      "type": "readonly [number, number]",
      "default": "[0, 100]",
      "description": "The allowed range as [lower, upper]."
    },
    {
      "name": "step",
      "type": "number",
      "default": "1",
      "description": "The increment between values."
    },
    {
      "name": "minimumValueLabel",
      "type": "string",
      "description": "Text at the low end."
    },
    {
      "name": "maximumValueLabel",
      "type": "string",
      "description": "Text at the high end."
    },
    {
      "name": "minimumValueImage",
      "type": "string",
      "description": "An SF Symbol at the low end."
    },
    {
      "name": "maximumValueImage",
      "type": "string",
      "description": "An SF Symbol at the high end."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## Stepper

`Stepper` steps a number up and down. It throws on the same invalid ranges as
`Slider`.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PartySize() {
  const [size, setSize] = useState(2)

  return (
    <iOS.Stepper
      label="Guests"
      value={size}
      onValueChange={setSize}
      in={[1, 12]}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#StepperProps"
  data={[
    {
      "name": "value",
      "required": true,
      "type": "number | NativeState<number>",
      "description": "The current value, or a native state handle that withAnimation can animate."
    },
    {
      "name": "onValueChange",
      "required": true,
      "type": "(value: number) => void",
      "description": "A native step, with the new value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "description": "The text before the buttons."
    },
    {
      "name": "in",
      "type": "readonly [number, number]",
      "default": "[0, 100]",
      "description": "The allowed range as [lower, upper]."
    },
    {
      "name": "step",
      "type": "number",
      "default": "1",
      "description": "The amount each tap adds or removes."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## PasteButton

`PasteButton` renders SwiftUI's system Paste button for strings. SwiftUI
performs the paste without the usual pasteboard prompt. It carries the system
label, so `label` and `systemImage` are not props.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PasteField() {
  const [text, setText] = useState('')

  return (
    <>
      <iOS.PasteButton onPaste={(values) => setText(values.join('\n'))} />
      <iOS.Text text={text} />
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#PasteButtonProps"
  data={[
    {
      "name": "onPaste",
      "type": "(values: readonly string[]) => void",
      "description": "Every string from one paste."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## ShareLink

`ShareLink` opens the system share sheet for one item. It does not report
completion.

```tsx
import { iOS } from 'one/ios'

function ShareSite() {
  return <iOS.ShareLink label="Share" item="https://onestack.dev" itemType="url" />
}
```

Changing `item` and `itemType` changes what the next share sheet receives.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ShareLinkProps"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The button title."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "description": "An SF Symbol shown with the title."
    },
    {
      "name": "item",
      "type": "string",
      "description": "The text or URL to share."
    },
    {
      "name": "itemType",
      "type": "\"text\" | \"url\"",
      "description": "How iOS receives the item. A URL gets a link preview."
    },
    {
      "name": "subject",
      "type": "string",
      "description": "A subject, for activities such as Mail."
    },
    {
      "name": "message",
      "type": "string",
      "description": "Text shared with the item."
    }
  ]}
/>

`disabled` is a SwiftUI modifier set through `swiftStyle`.

## SignInWithAppleButton

`SignInWithAppleButton` starts the Apple sign in flow.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function AppleSignIn({ signedIn }: { signedIn: (user: string) => void }) {
  const [error, setError] = useState('')

  return (
    <>
      <iOS.SignInWithAppleButton
        label="signIn"
        requestedScopes={['email']}
        onCompletion={(completion) => {
          if (completion.type === 'success') signedIn(completion.user)
          else if (completion.type === 'failed') setError(completion.message)
        }}
      />
      <iOS.Text text={error} />
    </>
  )
}
```

A completion is `{ type: 'success', user, email, givenName, familyName,
identityToken, authorizationCode }`, `{ type: 'failed', message }`, or
`{ type: 'cancelled' }`.

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#SignInWithAppleButtonProps"
  data={[
    {
      "name": "onCompletion",
      "type": "(completion: SignInWithAppleButtonCompletion) => void",
      "description": "The result: success, failed, or cancelled."
    },
    {
      "name": "requestedScopes",
      "type": "readonly (\"fullName\" | \"email\")[]",
      "description": "The user details to request."
    },
    {
      "name": "nonce",
      "type": "string",
      "description": "A replay protection nonce passed through to Apple."
    },
    {
      "name": "label",
      "type": "\"signIn\" | \"continue\" | \"signUp\"",
      "description": "The system button title."
    }
  ]}
/>

## PayWithApplePayButton

`PayWithApplePayButton` shows the system Apple Pay button and runs `onPress`
on tap. `label` picks the artwork's verb and the `payWithApplePayButtonStyle`
modifier in `swiftStyle` picks its color. The button only reports the tap:
presenting the payment sheet takes native code.

```tsx
import { iOS } from 'one/ios'

function CheckoutButton({ startCheckout }: { startCheckout: () => void }) {
  return (
    <iOS.PayWithApplePayButton
      label="buy"
      swiftStyle={{ payWithApplePayButtonStyle: 'black' }}
      onPress={startCheckout}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#PayWithApplePayButtonProps"
  data={[
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Runs on tap."
    },
    {
      "name": "label",
      "type": "PayWithApplePayButtonLabel",
      "default": "\"plain\"",
      "description": "plain, buy, addMoney, book, checkout, continue, contribute, donate, inStore, order, reload, rent, setUp, subscribe, support, tip, or topUp."
    }
  ]}
/>

`payWithApplePayButtonStyle` and `disabled` are SwiftUI modifiers set through
`swiftStyle`. The style is `white`, `whiteOutline`, `black`, or `automatic`.

## AddPassToWalletButton

`AddPassToWalletButton` shows the system add-to-wallet button and runs
`onPress` on tap. The artwork has no label variant, only two black styles,
set with the `addPassToWalletButtonStyle` modifier in `swiftStyle`. Adding
the pass itself takes native code.

```tsx
import { iOS } from 'one/ios'

function WalletButton({ addPass }: { addPass: () => void }) {
  return (
    <iOS.AddPassToWalletButton
      swiftStyle={{ addPassToWalletButtonStyle: 'blackOutline' }}
      onPress={addPass}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#AddPassToWalletButtonProps"
  data={[
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Runs on tap."
    }
  ]}
/>

`addPassToWalletButtonStyle` and `disabled` are SwiftUI modifiers set through
`swiftStyle`. The style is `black` or `blackOutline`.

## EditButton

`EditButton` is SwiftUI's edit button, with only the shared props. Put it
inside a native `List`; its label changes from **Edit** to **Done** and back
when tapped.

```tsx
import { iOS } from 'one/ios'

function EditableList() {
  return (
    <iOS.List>
      <iOS.Section title="Items">
        <iOS.EditButton />
        <iOS.Text text="Alpha" />
        <iOS.Text text="Beta" />
      </iOS.Section>
    </iOS.List>
  )
}
```

`List` does not expose SwiftUI row deletion or moves yet, so the button only
switches its own label.

## RenameButton

`RenameButton` is SwiftUI's rename button, with only the shared props. It runs
the rename action its view provides: pass a callback as
`swiftStyle={{ renameAction }}`. Without one it does nothing.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Renamable() {
  const [editingTitle, setEditingTitle] = useState(false)

  return (
    <>
      <iOS.RenameButton swiftStyle={{ renameAction: () => setEditingTitle(true) }} />
      <iOS.Text text={editingTitle ? 'Editing' : 'Idle'} />
    </>
  )
}
```

## LocationButton

`LocationButton` is CoreLocation's location button. A tap grants one-time
location authorization without a permission prompt, then runs `onAction`. Read
the position with [Location](location.md) inside `onAction`.

```tsx
import { iOS } from 'one/ios'

function LocateMe({ locate }: { locate: () => void }) {
  return <iOS.LocationButton title="currentLocation" onAction={locate} />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#LocationButtonProps"
  data={[
    {
      "name": "onAction",
      "type": "() => void",
      "description": "Runs after the tap grants authorization."
    },
    {
      "name": "title",
      "type": "\"currentLocation\" | \"sendCurrentLocation\" | \"sendMyCurrentLocation\" | \"shareCurrentLocation\" | \"shareMyCurrentLocation\" | \"\"",
      "default": "\"currentLocation\"",
      "description": "The system label. \"\" shows only the location arrow."
    }
  ]}
/>

## ShortcutsLink

`ShortcutsLink` opens this app's page in the Shortcuts app, where people find
the shortcuts its App Intents provide. `onAction` runs after the tap launches
Shortcuts.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function AppShortcuts() {
  const [launched, setLaunched] = useState(false)

  return (
    <>
      <iOS.ShortcutsLink onAction={() => setLaunched(true)} />
      {launched ? <iOS.Text text="Opened Shortcuts" /> : null}
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ShortcutsLinkProps"
  data={[
    {
      "name": "onAction",
      "type": "() => void",
      "description": "Runs after the tap launches Shortcuts."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI controls | Throws | Throws |
| Values | Native models | None | None |
| System flows | Apple sheets | None | None |

## Limits and gotchas

- **Controlled values reset with a revision bump.** A new value alone loses to
  an unacknowledged native edit; increase `revision` in the same render to
  reset the control from the outside.
- **Ranges are checked at render.** Slider and Stepper throw unless every
  number is finite, the minimum is below the maximum, the step is above zero,
  and the value sits inside the range.
- **A button takes a label or children, never both.** Children with a label
  or system image throw, as does a button with none of label, system image,
  or children.
- **Pay and wallet buttons only report the tap.** The payment sheet and the
  pass itself need native code beyond these views.
