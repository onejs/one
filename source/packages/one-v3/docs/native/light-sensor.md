---
title: Light Sensor
description: Ambient light level in lux, where the platform exposes a light sensor
---

`One.LightSensor` streams the ambient light level in lux, for things
like switching to a dark theme in a dim room.

Only the web delivers readings today, through the browser's
`AmbientLightSensor` where the browser exposes it. iOS has no public
ambient light API, so the sensor always reads unavailable there and
listeners never fire. macOS reads unavailable and throws from
`addListener` and `setUpdateInterval`. Android has no implementation:
`One.LightSensor` is missing there. Always check `isAvailable()` and
offer a manual setting.

## Usage

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function LightLevel() {
  const [lux, setLux] = useState<number | null>(null)

  useEffect(() => {
    if (!One.LightSensor.isAvailable()) return
    const subscription = One.LightSensor.addListener((event) => {
      setLux(event.illuminance)
    })
    return () => subscription.remove()
  }, [])

  if (lux === null) return null
  return <span>{lux.toFixed(0)} lux</span>
}
```

`isAvailable` is synchronous. Each listener gets readings until you call
`remove()` on its subscription.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "isAvailable",
      "type": "() => boolean",
      "description": "Whether this device can report light."
    },
    {
      "name": "setUpdateInterval",
      "type": "(intervalMs: number) => void",
      "description": "Requested delivery interval. Throws for a negative or non-finite number. No effect on web."
    },
    {
      "name": "addListener",
      "type": "(listener: (event: LightSensorMeasurement) => void) => LightSensorSubscription",
      "description": "Receive readings. Throws when the listener is not a function."
    }
  ]}
/>

<PropsTable
  title="LightSensorMeasurement"
  source="light-sensor/types.ts#LightSensorMeasurement"
  data={[
    {
      "name": "illuminance",
      "type": "number",
      "description": "Ambient light in lux."
    },
    {
      "name": "timestamp",
      "type": "number",
      "description": "When the reading arrived, in Unix seconds on web."
    }
  ]}
/>

`LightSensorSubscription` has one method, `remove()`, which stops that
listener.

## Platform differences

| | iOS | macOS | Android | Web |
| --- | --- | --- | --- | --- |
| `isAvailable()` | `false` | `false` | Missing | `true` where the browser has `AmbientLightSensor` |
| Readings | Never | `addListener` throws | Missing | Live |

## Examples

### Switch theme by ambient light

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function useAmbientTheme() {
  const [dark, setDark] = useState(false)

  useEffect(() => {
    if (!One.LightSensor.isAvailable()) return
    const subscription = One.LightSensor.addListener((event) => {
      setDark(event.illuminance < 30)
    })
    return () => subscription.remove()
  }, [])

  return dark ? 'dark' : 'light'
}
```

Below about 30 lux is a dim room. Let a theme the user picked win over
this signal.

### Read once

```tsx
import { One } from 'one'

async function readLight(timeoutMs = 5000): Promise<number | null> {
  if (!One.LightSensor.isAvailable()) return null
  return new Promise((resolve) => {
    const timer = setTimeout(() => {
      subscription.remove()
      resolve(null)
    }, timeoutMs)
    const subscription = One.LightSensor.addListener((event) => {
      clearTimeout(timer)
      subscription.remove()
      resolve(event.illuminance)
    })
  })
}
```

Subscribe, take the first reading, and remove the listener. The timeout
resolves `null` when no reading arrives.
