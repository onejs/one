---
title: Brightness
description: App and system screen brightness
---

`One.Brightness` reads and sets the screen brightness for your app. Use it
for video players, barcode scanners, and night modes that need the screen
brighter or dimmer than the user's setting.

On iOS it reads and writes `UIScreen.main.brightness`. On Android it sets the
window's `screenBrightness`, and the system brightness once people grant
the app permission to modify system settings. On web
reads resolve 1, writes do nothing, permissions read denied, and listeners
never fire.

The `getSystem` family and the permission calls exist for the system-wide
brightness Android allows apps to change. iOS has no such setting, so there
they read the app value or a fixed default and change nothing.

## Usage

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useFullBrightness() {
  useEffect(() => {
    async function boost() {
      const initial = await One.Brightness.get()
      await One.Brightness.set(1)
      return initial
    }
    const initial = boost()
    return () => {
      void initial.then((value) => One.Brightness.set(value))
    }
  }, [])
}
```

Saving the starting value and restoring it on unmount leaves the user's
brightness as it was. A value outside 0 to 1 throws before anything
changes.

## How it works

`get` and `set` take a number from 0 to 1. On iOS a set brightness lasts
until the device locks, even after your screen is gone. `addListener`
receives `{ brightness }` whenever the screen brightness changes. The iOS
simulator never sends brightness notifications for a programmatic set, so
listeners stay quiet there while `get` still reads back every `set`.

On iOS the system family has nothing to change: `getSystem` resolves the
app brightness, `getSystemMode` resolves `'unknown'`, `isUsingSystem`
resolves true, `setSystem`, `setSystemMode` and `restoreSystem` resolve
without doing anything, and both permission calls resolve granted without
a prompt.

## API reference

<PropsTable
  title="Methods: app"
  data={[
    {
      "name": "get",
      "type": "() => Promise<number>",
      "description": "The app brightness, 0 to 1."
    },
    {
      "name": "set",
      "type": "(value: number) => Promise<void>",
      "description": "Set the app brightness. Out of range throws."
    },
    {
      "name": "isUsingSystem",
      "type": "() => Promise<boolean>",
      "description": "Whether the app follows the system value."
    },
    {
      "name": "restoreSystem",
      "type": "() => Promise<void>",
      "description": "Drop the app override."
    },
    {
      "name": "isAvailable",
      "type": "() => boolean",
      "description": "Whether brightness reads work here."
    },
    {
      "name": "addListener",
      "type": "(listener: (event: BrightnessEvent) => void) => BrightnessSubscription",
      "description": "Called when the screen brightness changes. Never fires on web."
    }
  ]}
/>

<PropsTable
  title="Methods: system"
  data={[
    {
      "name": "getSystem",
      "type": "() => Promise<number>",
      "description": "The system brightness. On iOS, the app brightness."
    },
    {
      "name": "setSystem",
      "type": "(value: number) => Promise<void>",
      "description": "Set the system brightness. Does nothing on iOS and web."
    },
    {
      "name": "getSystemMode",
      "type": "() => Promise<BrightnessMode>",
      "description": "Unknown, automatic, or manual."
    },
    {
      "name": "setSystemMode",
      "type": "(mode: BrightnessMode) => Promise<void>",
      "description": "Set manual or automatic. Does nothing on iOS and web."
    },
    {
      "name": "getPermissions",
      "type": "() => Promise<BrightnessPermissionResponse>",
      "description": "The grant for system writes, without prompting. Granted on iOS, denied on web."
    },
    {
      "name": "requestPermissions",
      "type": "() => Promise<BrightnessPermissionResponse>",
      "description": "Ask for that grant. Same results as getPermissions on iOS and web."
    }
  ]}
/>

<PropsTable
  title="Permission"
  source="brightness/types.ts#BrightnessPermissionResponse"
  data={[
    {
      "name": "status",
      "type": "BrightnessPermissionStatus",
      "description": "Granted, denied, or undetermined."
    },
    {
      "name": "granted",
      "type": "boolean",
      "description": "Whether system writes may run."
    },
    {
      "name": "canAskAgain",
      "type": "boolean",
      "description": "Whether settings may still grant it."
    }
  ]}
/>

<PropsTable
  title="Event"
  source="brightness/types.ts#BrightnessEvent"
  data={[
    {
      "name": "brightness",
      "type": "number",
      "description": "The new app brightness, 0 to 1."
    }
  ]}
/>

<PropsTable
  title="Subscription"
  source="brightness/types.ts#BrightnessSubscription"
  data={[
    {
      "name": "remove",
      "type": "() => void",
      "description": "Stop this listener."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| App brightness | `UIScreen` | Not implemented | Always 1 |
| System brightness | The app value | Not in the host | Always 1 |
| Mode | `'unknown'` | Not in the host | `'unknown'` |
| Events | Yes, not in the simulator | Not in the host | Never |
| Grant | Always granted | Not in the host | Denied |

## Limits and gotchas

- **Restore what you set.** On iOS a set brightness outlives your screen
  until the device locks. Save the starting value and write it back.
- **Simulator listeners stay quiet.** iOS never sends the notification
  there. Test listeners on a device.
- **The mode setter takes two modes.** `'unknown'` is read-only; only
  `'manual'` and `'automatic'` can be passed to `setSystemMode`.

## Examples


### Dim for a night mode

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useNightDim(night: boolean) {
  useEffect(() => {
    if (!night) return
    async function dim() {
      const initial = await One.Brightness.get()
      await One.Brightness.set(0.2)
      return initial
    }
    const initial = dim()
    return () => {
      void initial.then((value) => One.Brightness.set(value))
    }
  }, [night])
}
```

The cleanup restores brightness when night mode turns off or the screen
unmounts, whichever comes first.
