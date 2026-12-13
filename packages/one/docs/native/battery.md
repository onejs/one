---
title: Battery
description: Battery level, charging state, and low power mode
---

`One.Battery` reports the battery level, charging state, and low power
mode, through one-time reads, change listeners, and hooks. Use it to put
off heavy work while on battery, to warn before a long capture, or to drop
optional effects in low power mode.

On iOS it reads `UIDevice` for level and state and `ProcessInfo` for low
power mode. On Android it reads `BatteryManager` and battery change
broadcasts, and `PowerManager` for battery saver. On web the Battery Status
API supplies reads and listeners where the browser has it.

## Usage

```tsx
import { useBatteryLevel } from 'one'

function Level() {
  const level = useBatteryLevel()
  return <>{level < 0 ? 'unknown' : `${Math.round(level * 100)}%`}</>
}
```

Each hook reads once, then follows changes: `useBatteryLevel`,
`useBatteryState`, `useLowPowerMode`, and `usePowerState` for all three.
A level below zero means the device does not report one.

## How it works

`getLevel` resolves 0 to 1, or -1 when the device reports no level.
`getState` resolves `'unknown'`, `'unplugged'`, `'charging'`, `'full'`, or
`'notCharging'`; iOS never reports `'notCharging'`. `getPowerState` reads
level, state, and low power mode together. `isAvailable` is synchronous:
on iOS it is true on a device and false in the simulator; on web it is
true when the browser has the Battery Status API.

Each listener receives one object, `{ batteryLevel }`, `{ batteryState }`,
or `{ lowPowerMode }`, and returns a subscription with `remove`. iOS sends
level changes at most once a minute, so level UI moves in coarse steps.

On web, without the Battery Status API, reads resolve 1, `'unknown'`, and
false, and listeners never fire. With it, the state is `'charging'` or
`'unplugged'`, and low power mode always reads false.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getLevel",
      "type": "() => Promise<number>",
      "description": "Level 0 to 1, or -1 when unreported."
    },
    {
      "name": "getState",
      "type": "() => Promise<BatteryState>",
      "description": "Unknown, unplugged, charging, full, or notCharging."
    },
    {
      "name": "getPowerState",
      "type": "() => Promise<BatteryPowerState>",
      "description": "Level, state, and low power mode in one read."
    },
    {
      "name": "isLowPowerModeEnabled",
      "type": "() => Promise<boolean>",
      "description": "Whether Low Power Mode is on."
    },
    {
      "name": "isAvailable",
      "type": "() => boolean",
      "description": "Whether battery reads work here."
    },
    {
      "name": "addLevelListener",
      "type": "(listener: (event: BatteryLevelEvent) => void) => BatterySubscription",
      "description": "Hear coarse level changes."
    },
    {
      "name": "addStateListener",
      "type": "(listener: (event: BatteryStateEvent) => void) => BatterySubscription",
      "description": "Hear charging state changes."
    },
    {
      "name": "addLowPowerModeListener",
      "type": "(listener: (event: BatteryPowerModeEvent) => void) => BatterySubscription",
      "description": "Hear power mode flips."
    }
  ]}
/>

The hooks `useBatteryLevel`, `useBatteryState`, `useLowPowerMode`, and
`usePowerState` are named exports from `one`.

<PropsTable
  title="Power state"
  source="battery/types.ts#BatteryPowerState"
  data={[
    {
      "name": "batteryLevel",
      "type": "number",
      "description": "Level 0 to 1, or -1 when unreported."
    },
    {
      "name": "batteryState",
      "type": "BatteryState",
      "description": "The charging state."
    },
    {
      "name": "lowPowerMode",
      "type": "boolean",
      "description": "Whether power saving is on."
    }
  ]}
/>

<PropsTable
  title="Level event"
  source="battery/types.ts#BatteryLevelEvent"
  data={[
    {
      "name": "batteryLevel",
      "type": "number",
      "description": "Level 0 to 1, or -1 when unreported."
    }
  ]}
/>

<PropsTable
  title="State event"
  source="battery/types.ts#BatteryStateEvent"
  data={[
    {
      "name": "batteryState",
      "type": "BatteryState",
      "description": "The new charging state."
    }
  ]}
/>

<PropsTable
  title="Power mode event"
  source="battery/types.ts#BatteryPowerModeEvent"
  data={[
    {
      "name": "lowPowerMode",
      "type": "boolean",
      "description": "The new power mode."
    }
  ]}
/>

<PropsTable
  title="Subscription"
  source="battery/types.ts#BatterySubscription"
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
| Level | `UIDevice` | Not implemented | Battery Status API |
| Level events | At most once a minute | Not in the host | On change |
| States | Four | Not in the host | Three |
| Low power mode | `ProcessInfo` | Not in the host | Always false |

## Limits and gotchas

- **Level events are coarse.** iOS sends them at most once a minute. Do
  not animate from them.
- **Minus one means unknown.** Simulators and some hardware report no
  level. Show an unknown state instead of zero percent.
- **Handle every state.** The type includes `'notCharging'`, which iOS and
  web never send.
- **Low power mode is a hint.** The OS does not enforce anything; drop
  optional work yourself when it turns on.

## Examples

### Warn before a long export

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function ExportWarning() {
  const [low, setLow] = useState(false)

  useEffect(() => {
    One.Battery.getPowerState().then((power) => {
      setLow(power.batteryLevel >= 0 && power.batteryLevel < 0.2)
    })
  }, [])

  if (!low) return null
  return <span>Battery is low. Plug in before exporting.</span>
}
```

The `>= 0` check keeps an unknown level from triggering the warning.

### Pause effects in low power mode

```tsx
import { useLowPowerMode } from 'one'

function Effects({ children }: { children: React.ReactNode }) {
  const lowPowerMode = useLowPowerMode()
  if (lowPowerMode) return null
  return <>{children}</>
}
```

The hook re-renders when the mode changes, so decorative layers drop out
without a listener in the screen.
