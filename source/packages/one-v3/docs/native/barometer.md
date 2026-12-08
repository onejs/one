---
title: Barometer
description: Air pressure and relative altitude from the device barometer
---

`One.Barometer` streams air pressure and relative altitude from the device
barometer. Use it for weather-aware UI, elevation gain on hikes, and
floor-change hints indoors.

On iOS it uses `CMAltimeter` from Core Motion. Android has no
implementation yet, and its host does not include `One.Barometer`. Browsers
have no barometer, so on web `isAvailable()` is false and listeners never
fire.

## Usage

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function Pressure() {
  const [pressure, setPressure] = useState<number | null>(null)

  useEffect(() => {
    if (!One.Barometer.isAvailable()) return
    One.Barometer.setUpdateInterval(1000)
    const subscription = One.Barometer.addListener((event) => {
      setPressure(event.pressure)
    })
    return () => subscription.remove()
  }, [])

  if (pressure === null) return null
  return <span>{pressure.toFixed(1)} hPa</span>
}
```

The first listener starts the sensor, so no event is missed between
subscribing and the first reading. Removing the last listener stops it.

## How it works

`isAvailable` is synchronous and reports whether the device has
relative-altitude hardware. Each event carries pressure in hectopascals
(iOS reports kilopascals; One converts), the relative altitude in meters
above the first reading, and a timestamp in seconds since boot. The
altimeter has no interval API, so `setUpdateInterval` checks its argument
and is otherwise ignored; events arrive at the hardware's rate.

On a physical iOS device the altimeter delivers nothing until the app has a
motion usage description; set `native.app.pedometer.usage` (see
[Pedometer](pedometer.md)). A bad interval or a listener that is not a
function throws before subscribing.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "isAvailable",
      "type": "() => boolean",
      "description": "Whether this device has a barometer."
    },
    {
      "name": "setUpdateInterval",
      "type": "(intervalMs: number) => void",
      "description": "Checked, then ignored: iOS delivers at the altimeter's rate."
    },
    {
      "name": "addListener",
      "type": "(listener: (event: BarometerMeasurement) => void) => BarometerSubscription",
      "description": "Stream pressure events."
    }
  ]}
/>

<PropsTable
  title="Measurement"
  source="barometer/types.ts#BarometerMeasurement"
  data={[
    {
      "name": "pressure",
      "type": "number",
      "description": "Hectopascals."
    },
    {
      "name": "relativeAltitude",
      "type": "number",
      "description": "Meters above the first reading."
    },
    {
      "name": "timestamp",
      "type": "number",
      "description": "Seconds since boot."
    }
  ]}
/>

<PropsTable
  title="Subscription"
  source="barometer/types.ts#BarometerSubscription"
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
| Source | `CMAltimeter` | Not implemented | None |
| Pressure | Hectopascals | Not in the host | Never fires |
| Altitude | Above first reading | Not in the host | Never fires |
| Interval | Ignored | Not in the host | Ignored |
| Setup | Motion usage text | None | None |

## Limits and gotchas

- **Altitude is relative, not elevation.** It is meters above the first
  reading since the sensor started. To re-anchor, remove every listener and
  subscribe again.
- **The interval does nothing.** iOS delivers at the altimeter's rate
  whatever interval is set.
- **iOS needs the motion usage text.** Without `native.app.pedometer.usage`
  the altimeter stays silent on physical devices.
- **Timestamps are boot-relative.** Compare them with each other, not with
  wall-clock time.
- **Android.** Guard shared code with `One.platform !== 'android'` until
  Android has an implementation.

## Examples

### Track elevation gain on a hike

```tsx
import { useEffect, useRef, useState } from 'react'
import { One } from 'one'

function ElevationGain() {
  const [gain, setGain] = useState(0)
  const lowest = useRef<number | null>(null)

  useEffect(() => {
    if (!One.Barometer.isAvailable()) return
    const subscription = One.Barometer.addListener((event) => {
      if (event.relativeAltitude === undefined) return
      if (lowest.current === null) lowest.current = event.relativeAltitude
      setGain(Math.max(0, event.relativeAltitude - lowest.current))
    })
    return () => subscription.remove()
  }, [])

  return <span>Climbed {gain.toFixed(0)} m</span>
}
```

Gain is measured from the lowest reading, so descents never subtract from
it.

### Read the pressure once

```tsx
import { One } from 'one'

async function readPressure(timeoutMs = 5000): Promise<number | null> {
  if (!One.Barometer.isAvailable()) return null
  return new Promise((resolve) => {
    const timer = setTimeout(() => {
      subscription.remove()
      resolve(null)
    }, timeoutMs)
    const subscription = One.Barometer.addListener((event) => {
      clearTimeout(timer)
      subscription.remove()
      resolve(event.pressure)
    })
  })
}
```

A single reading still goes through a listener, removed on the first event.
The timeout resolves null when the sensor stays silent, as it does without
the motion usage text.
