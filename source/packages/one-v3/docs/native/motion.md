---
title: Motion Sensors
description: Subscribe to accelerometer, gyroscope, magnetometer, and device motion
---

`One.Motion` reports which motion sensors the device has and streams
readings from them, for tilt controls, shake detection and levels. For
step counts, use [Pedometer](pedometer.md).

On iOS readings come from `CMMotionManager` in Core Motion, delivered on
a dedicated operation queue. On Android they come from `SensorManager`,
delivered on a worker thread. On web `DeviceMotionEvent` supplies
acceleration and rotation rate, and `DeviceOrientationEvent` supplies
attitude. On macOS every sensor reads unavailable and `addListener`
throws. Linux has no implementation: `One.Motion` is missing there.

## Usage

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function Tilt() {
  const [tilt, setTilt] = useState(0)

  useEffect(() => {
    if (!One.Motion.getAvailability().accelerometer) return
    return One.Motion.addListener(
      'accelerometer',
      100,
      (reading) => setTilt(reading.value.x),
      (error) => console.error(error.code, error.message)
    )
  }, [])

  return <span>Tilt: {tilt.toFixed(2)} g</span>
}
```

`getAvailability` is synchronous, so the effect returns early on hardware
without the sensor. The function `addListener` returns is the effect's
cleanup.

## How it works

`getAvailability` returns four booleans: accelerometer, gyroscope,
magnetometer, and fused device motion. Check it first, since tablets and
simulators can lack sensors; the iOS simulator has no physical motion
input at all. `addListener` takes the sensor, an interval from 0 to 1000
milliseconds, a reading callback, and an error callback, and returns an
idempotent remover. Zero requests the fastest hardware rate; a positive
interval requests that delay, clamped to the hardware minimum. Core
Motion clamps to its limit, commonly about 100 Hz, while Android uses
the fastest constant for zero and each sensor's minimum delay above it.
The OS controls the actual frequency, so callbacks can run slower than
requested. No permission is needed on iOS or Android. The app does not
declare Android's `HIGH_SAMPLING_RATE_SENSORS`, so Android 12 and later
cap delivery at 200 Hz.

Every reading carries a Unix timestamp, the sensor name, and an x, y, z
value in device coordinates: x right, y up, z out of the screen.
Accelerometer values use units of gravity, gyroscope radians per second,
and magnetometer microteslas. For device motion the value is gravity-free
user acceleration, plus gravity, user acceleration, rotation rate, and
attitude vectors, with attitude x, y, z as roll, pitch, and yaw in
radians. Android values are converted to Core Motion's signs and units,
and Android device motion fuses linear acceleration, gravity, gyroscope,
and rotation vector sensors. Attitude uses an arbitrary horizontal
reference on both platforms; yaw is not a compass heading.

Errors reach the error callback: the sensor is absent, the interval is
invalid, or the stream failed. The wrapper throws a `TypeError` for a bad
sensor or callback and a `RangeError` for a bad interval before anything
subscribes.

On web each subscription keeps its own interval and remover, and
device-motion fields are omitted when the browser does not provide them.
Magnetometer readings are unavailable since these events expose no
magnetic vectors. Availability starts false and turns true only after
finite readings arrive; call `getAvailability` to start observing without
prompting, and call `addListener` from a user gesture where the browser
gates motion behind permission, with a refusal arriving as
`E_MOTION_PERMISSION`. Browsers control the rate and can suspend events
in hidden pages. Server rendering reports every sensor false and keeps
inert listeners.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getAvailability",
      "type": "() => MotionAvailability",
      "description": "Which sensors this device can stream."
    },
    {
      "name": "addListener",
      "type": "(sensor: MotionSensor, intervalMs: number, onReading: (reading: MotionReading) => void, onError: (code: string, message: string) => void) => () => void",
      "description": "Stream a sensor. Interval 0 to 1000. Returns a remover."
    }
  ]}
/>

<PropsTable
  title="Availability"
  source="specs/OneMotion.nitro.ts#MotionAvailability"
  data={[
    {
      "name": "accelerometer",
      "type": "boolean",
      "description": "Whether acceleration streams."
    },
    {
      "name": "gyroscope",
      "type": "boolean",
      "description": "Whether rotation rate streams."
    },
    {
      "name": "magnetometer",
      "type": "boolean",
      "description": "Whether magnetic field streams."
    },
    {
      "name": "deviceMotion",
      "type": "boolean",
      "description": "Whether fused motion streams."
    }
  ]}
/>

<PropsTable
  title="Reading"
  source="specs/OneMotion.nitro.ts#MotionReading"
  data={[
    {
      "name": "sensor",
      "type": "MotionSensor",
      "description": "Which sensor produced this reading."
    },
    {
      "name": "timestampMs",
      "type": "number",
      "description": "Unix time of the reading."
    },
    {
      "name": "value",
      "type": "MotionVector",
      "description": "The x, y, z measurement."
    },
    {
      "name": "gravity",
      "type": "MotionVector",
      "description": "Gravity vector. Device motion only."
    },
    {
      "name": "userAcceleration",
      "type": "MotionVector",
      "description": "Gravity-free acceleration. Device motion only."
    },
    {
      "name": "rotationRate",
      "type": "MotionVector",
      "description": "Rotation rate. Device motion only."
    },
    {
      "name": "attitude",
      "type": "MotionVector",
      "description": "Roll, pitch, yaw. Device motion only."
    }
  ]}
/>

<PropsTable
  title="Vector"
  source="specs/OneMotion.nitro.ts#MotionVector"
  data={[
    {
      "name": "x",
      "type": "number",
      "description": "Right in device coordinates."
    },
    {
      "name": "y",
      "type": "number",
      "description": "Up in device coordinates."
    },
    {
      "name": "z",
      "type": "number",
      "description": "Out of the screen."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Engine | Core Motion | Sensors | Web events |
| Thread | Own queue | Worker | Main |
| Fastest | About 100 Hz | 200 Hz (Android 12+) | Browser decides |
| Magnet | Yes | Yes | No |
| Permission | None | None | Prompt on some browsers |

## Limits and gotchas

- **Zero means fastest, not instant.** The hardware minimum still
  applies, and the OS can deliver slower than requested. Design for
  irregular arrival.
- **Remove listeners on unmount.** The hardware stream runs until the
  last listener leaves; a leaked listener drains the battery.
- **Simulators have no motion.** Availability reads false there, so gate
  motion UI behind the flags and prove live values on hardware.
- **Yaw is not a heading.** Attitude yaw uses an arbitrary reference.
  Use a compass API for true north.
- **Web magnetometers do not exist here.** The browser events carry no
  magnetic vectors, so that sensor never becomes available on web.

## Examples

### Detect a shake

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useShake(onShake: () => void, threshold = 2.5) {
  useEffect(() => {
    if (!One.Motion.getAvailability().accelerometer) return
    let last = 0
    return One.Motion.addListener(
      'accelerometer',
      50,
      (reading) => {
        const { x, y, z } = reading.value
        const magnitude = Math.sqrt(x * x + y * y + z * z)
        const now = Date.now()
        if (magnitude > threshold && now - last > 1000) {
          last = now
          onShake()
        }
      },
      () => {}
    )
  }, [onShake, threshold])
}
```

Total acceleration magnitude spikes on a shake regardless of direction.
The one-second cooldown keeps one shake from firing twice.

### Show a level

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function Level() {
  const [pitch, setPitch] = useState(0)

  useEffect(() => {
    if (!One.Motion.getAvailability().deviceMotion) return
    return One.Motion.addListener(
      'deviceMotion',
      100,
      (reading) => {
        if (reading.attitude) setPitch(reading.attitude.y)
      },
      () => {}
    )
  }, [])

  return <span>Pitch: {(pitch * 57.3).toFixed(1)} degrees</span>
}
```

Device motion fuses the sensors into a stable attitude, so the level
reads smoothly without your own filtering.
