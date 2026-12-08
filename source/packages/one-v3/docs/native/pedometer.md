---
title: Pedometer
description: Live step count and step history from the device pedometer
---

`One.Pedometer` counts steps: a live count since you started watching,
and the past week's history. Use it for step goals and activity summaries.

On iOS it uses `CMPedometer` from Core Motion. On web and macOS there is no
pedometer: `isAvailable()` is `false` and permissions read denied; on web
watches never fire and history rejects, and on macOS `watchStepCount`
throws. Android and Linux have no implementation: `One.Pedometer` is
missing there.

## Usage

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function StepCount() {
  const [steps, setSteps] = useState(0)

  useEffect(() => {
    if (!One.Pedometer.isAvailable()) return
    const subscription = One.Pedometer.watchStepCount((result) => {
      setSteps(result.steps)
    })
    return () => subscription.remove()
  }, [])

  return <span>{steps} steps</span>
}
```

The count starts at zero when the watch starts. `remove()` stops it on
unmount.

## How it works

Step counting needs the motion permission. Set
`native.app.pedometer.usage`, which becomes `NSMotionUsageDescription`; the
same description covers the barometer. Permissions resolve a status of
granted, denied, or undetermined, plus `granted` and `canAskAgain`.

`isAvailable` is synchronous and reports whether the device can count
steps. `watchStepCount` streams `{ steps }` since the watch started.
`getStepCount` takes two `Date`s and reads the history Core Motion keeps
for the last seven days.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "isAvailable",
      "type": "() => boolean",
      "description": "Whether this device counts steps."
    },
    {
      "name": "watchStepCount",
      "type": "(listener: (result: PedometerResult) => void) => PedometerSubscription",
      "description": "Stream steps since now. First event is zero."
    },
    {
      "name": "getStepCount",
      "type": "(start: Date, end: Date) => Promise<PedometerResult>",
      "description": "Steps between two dates within the last seven days."
    },
    {
      "name": "getPermissions",
      "type": "() => Promise<PedometerPermissionResponse>",
      "description": "The motion permission, without prompting."
    },
    {
      "name": "requestPermissions",
      "type": "() => Promise<PedometerPermissionResponse>",
      "description": "Ask for the motion permission."
    }
  ]}
/>

<PropsTable
  title="Result"
  source="pedometer/types.ts#PedometerResult"
  data={[
    {
      "name": "steps",
      "type": "number",
      "description": "Steps since the watch, or in the range."
    }
  ]}
/>

<PropsTable
  title="Permission"
  source="pedometer/types.ts#PedometerPermissionResponse"
  data={[
    {
      "name": "status",
      "type": "PedometerPermissionStatus",
      "description": "Granted, denied, or undetermined."
    },
    {
      "name": "granted",
      "type": "boolean",
      "description": "Whether counting may run."
    },
    {
      "name": "canAskAgain",
      "type": "boolean",
      "description": "Whether a prompt may still appear."
    }
  ]}
/>

<PropsTable
  title="Subscription"
  source="pedometer/types.ts#PedometerSubscription"
  data={[
    {
      "name": "remove",
      "type": "() => void",
      "description": "Stop the step stream."
    }
  ]}
/>

## Platform differences

| | iOS | macOS | Web |
| --- | --- | --- | --- |
| `isAvailable()` | When the device counts steps | `false` | `false` |
| Live steps | Yes | `watchStepCount` throws | Never fires |
| History | Seven days | Rejects | Rejects |
| Permission | Motion and fitness | Denied | Denied |

## Limits and gotchas

- **Watches start at zero.** The stream counts steps since watching
  started, not the day total. Use `getStepCount` for the day so far.
- **Motion permission gates counting.** Without the usage string the
  permission calls fail before any prompt. Set it before building.
- **The same prompt covers the barometer.** One iOS usage description
  unlocks both sensors; asking for one asks for both.

## Examples

### Cheer at a step goal

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function StepGoal({ goal }: { goal: number }) {
  const [steps, setSteps] = useState(0)

  useEffect(() => {
    async function watch() {
      const permission = await One.Pedometer.requestPermissions()
      if (!permission.granted || !One.Pedometer.isAvailable()) return
      return One.Pedometer.watchStepCount((result) => {
        setSteps(result.steps)
      })
    }
    const subscription = watch()
    return () => {
      void subscription.then((sub) => sub?.remove())
    }
  }, [])

  return <span>{steps >= goal ? 'Goal reached!' : `${steps} / ${goal}`}</span>
}
```

The cleanup waits for the pending subscription, so a watch that starts
after unmount is still removed.

### Show this week's total

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function WeekSteps() {
  const [total, setTotal] = useState<number | null>(null)

  useEffect(() => {
    async function load() {
      try {
        const week = await One.Pedometer.getStepCount(
          new Date(Date.now() - 7 * 86400_000),
          new Date()
        )
        setTotal(week.steps)
      } catch {
        setTotal(null)
      }
    }
    load()
  }, [])

  if (total === null) return null
  return <span>{total} steps this week</span>
}
```

A rejection, from a denied permission or a device without history, hides
the row instead of showing a wrong zero.
