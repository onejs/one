---
title: Haptics
description: Tactile feedback for selections, impacts, and outcomes on iOS and Android
---

`One.Haptics` plays the system's tactile feedback: a light tick as people
move through choices, a tap of a given weight when something lands, and a
pattern for success, warning, or error. iOS uses UIKit's feedback
generators, Android the view's `performHapticFeedback` (no vibrate
permission needed), and macOS `NSHapticFeedbackManager`. Web calls do
nothing.

The cross-platform methods are named for what happened, and each platform
plays its own feel for it. `performAndroidHaptics` plays Android's named
feedback constants directly.

## Usage

```tsx
import { One } from 'one'

function LikeButton({ liked, onToggle }: { liked: boolean; onToggle: () => void }) {
  return (
    <button type="button"
      onClick={() => {
        One.Haptics.impact('light')
        onToggle()
      }}
    >
      <span>{liked ? 'Liked' : 'Like'}</span>
    </button>
  )
}
```

The calls are synchronous and return nothing.

## How it works

**The JavaScript call.** Each method is a synchronous native call. The
style or type is checked first; an unknown value throws a `TypeError`
before anything reaches native code. Native code then hops to the main
thread, where feedback must run, and returns immediately.

**iOS.** One keeps one generator per style for the life of the app:
`UISelectionFeedbackGenerator`, a `UIImpactFeedbackGenerator` for each impact
style, and `UINotificationFeedbackGenerator`. Each call prepares the
generator and fires it, so rapid calls from a gesture stay crisp.

**Android.** Each call runs `performHapticFeedback` on the activity's root
view with a `HapticFeedbackConstants` value, and follows the system's
haptics setting. With no activity, such as in the background, the call
does nothing.

| Call | Constant |
| --- | --- |
| selection | `SEGMENT_TICK` |
| impact light, soft | `KEYBOARD_TAP` |
| impact medium, rigid | `VIRTUAL_KEY` |
| impact heavy | `LONG_PRESS` |
| success | `CONFIRM` |
| warning, error | `REJECT` |

**macOS.** `selection` plays the alignment pattern; `impact` plays level
change for heavy and rigid and generic otherwise; `success` plays
alignment and the other outcomes generic. Only trackpads with Force Touch
play them.

## API reference

<PropsTable
  title="Methods"
  source="haptics/types.ts#Haptics"
  data={[
    {
      "name": "selection",
      "type": "() => void",
      "description": "Moving between choices: a picker, a segment, a toggle."
    },
    {
      "name": "impact",
      "type": "(style: HapticImpact) => void",
      "description": "Something landed or snapped, at a weight."
    },
    {
      "name": "notification",
      "type": "(type: HapticNotification) => void",
      "description": "An outcome: success, warning, or error."
    },
    {
      "name": "performAndroidHaptics",
      "type": "(type: AndroidHaptic) => void",
      "description": "An Android feedback constant. Does nothing on iOS and web; throws on macOS."
    }
  ]}
/>

`HapticImpact` is `'light'`, `'medium'`, `'heavy'`, `'soft'`, or `'rigid'`.
`HapticNotification` is `'success'`, `'warning'`, or `'error'`.
`AndroidHaptic` is Expo's `AndroidHaptics` set as lowercase strings:
`'clock-tick'`, `'confirm'`, `'context-click'`, `'drag-start'`,
`'gesture-end'`, `'gesture-start'`, `'keyboard-press'`, `'keyboard-release'`,
`'keyboard-tap'`, `'long-press'`, `'no-haptics'`, `'reject'`,
`'segment-frequent-tick'`, `'segment-tick'`, `'text-handle-move'`,
`'toggle-off'`, `'toggle-on'`, `'virtual-key'`, and `'virtual-key-release'`.
Each name is the Android `HapticFeedbackConstants` value it plays. A constant
the device's Android version does not have plays nothing. From Expo, rename
`performAndroidHapticsAsync(AndroidHaptics.Confirm)` to
`performAndroidHaptics('confirm')`. It does nothing on iOS and web, but
throws on macOS, so guard it there.

```tsx
import { One } from 'one'

One.Haptics.performAndroidHaptics('toggle-on')
One.Haptics.performAndroidHaptics('segment-tick')
```

## Platform differences

| | iOS | Android | macOS | Web |
| --- | --- | --- | --- | --- |
| Engine | Feedback generators | View haptic feedback | `NSHapticFeedbackManager` | None |
| Soft and rigid | Their own feel | Same as light and medium | Rigid as heavy, soft as light | |
| `performAndroidHaptics` | No-op | Plays | Throws | No-op |

## Limits and gotchas

- **Never the only signal.** People turn haptics off, and some devices have
  no haptic motor. Pair every call with a visible change.
- **Match the call to the moment.** Use `selection` while a value changes,
  `impact` when something lands, and `notification` once per outcome. A
  success pattern on every tap stops meaning anything.
- **Throttle continuous gestures.** Fire `selection` when a value crosses to
  a new step, not on every move event.
- **Nothing happens without an activity on Android.** A call made while the
  app is in the background is dropped.

## Examples

### Tick through a stepper

```tsx examples/native/Quantity.tsx
import { useState } from 'react'
import { One } from 'one'

export function Quantity() {
  const [count, setCount] = useState(1)
  const change = (next: number) => {
    if (next < 1 || next > 9) return
    One.Haptics.selection()
    setCount(next)
  }
  return (
    <div style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
      <button type="button" onClick={() => change(count - 1)}>−</button>
      <span>{count}</span>
      <button type="button" onClick={() => change(count + 1)}>+</button>
    </div>
  )
}
```

The tick plays only when the value changes, so pressing past the limit gives
no false feedback.

### Confirm a save

```tsx examples/native/saveWithFeedback.tsx
import { One } from 'one'

export async function saveWithFeedback(save: () => Promise<void>, showError: (message: string) => void) {
  try {
    await save()
    One.Haptics.notification('success')
  } catch (error) {
    One.Haptics.notification('error')
    showError(String(error))
  }
}
```

The success and error patterns feel different, and the error still shows a
message for people who have haptics off.
