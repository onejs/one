---
title: Keep Awake
description: Keep the display from dimming while a screen needs it
---

`One.KeepAwake` stops the display from dimming and locking while a
screen must stay visible: a workout timer, a recipe step, a boarding
pass. Activate a tag when the work starts and deactivate the same tag
when it ends. The display stays on while any tag is active.

On iOS it sets the app-wide `isIdleTimerDisabled` flag. On macOS it holds
a `ProcessInfo` activity that blocks display and system idle sleep. On
web it holds a screen wake lock. Android has no implementation: `One.KeepAwake`
and `useKeepAwake` are missing there, so keep calls behind
`process.env.ONE_PLATFORM`.

## Usage

```tsx
import { One, useKeepAwake } from 'one'

function WorkoutScreen() {
  useKeepAwake('workout')
  return null
}

async function holdForStep() {
  await One.KeepAwake.activate('recipe-step')
}

async function releaseStep() {
  await One.KeepAwake.deactivate('recipe-step')
}
```

Use the hook when the screen's lifetime is the lock's lifetime: it
activates on mount and deactivates on unmount. Use `activate` and
`deactivate` for work that starts and ends outside render, such as a
timer callback.

## How it works

Active tags form one app-wide set, and the display stays on while the
set is non-empty. Two screens holding different tags never release each
other.

| API | Tag behavior |
| --- | --- |
| `activate()` and `deactivate()` | Without a tag, share one default tag so they pair with each other. |
| `setEnabled(true)` / `setEnabled(false)` | Activate and deactivate that same default tag. |
| `useKeepAwake()` | Without a tag, uses an id unique to its component instance so two mounted copies hold two separate claims. With a tag, shares that tag with matching `activate` calls. |
| Invalid tag | Any non-string tag throws synchronously with the same message on every platform. |

On web, `activate` resolves once the browser grants the lock and rejects
when the browser has no Screen Wake Lock API, the user refuses, or the
document is hidden. `isEnabled` reads the live lock, so it turns false
when the browser releases it. During server rendering every call
resolves, changes nothing, and `isEnabled` resolves to `false`.

## API reference

`activate`, `deactivate`, `isEnabled`, and `setEnabled` live on
`One.KeepAwake`; `useKeepAwake` is a named export from `one`.

<PropsTable
  title="Methods"
  source="specs/OneKeepAwake.nitro.ts#OneKeepAwake"
  data={[
    {
      "name": "activate",
      "type": "(tag?: string) => Promise<void>",
      "description": "Hold the display on under a tag. Omit the tag for the shared default."
    },
    {
      "name": "deactivate",
      "type": "(tag?: string) => Promise<void>",
      "description": "Release a tag. The display may sleep once no tags remain."
    },
    {
      "name": "isEnabled",
      "type": "() => Promise<boolean>",
      "description": "Whether any tag is active."
    },
    {
      "name": "setEnabled",
      "type": "(enabled: boolean) => Promise<void>",
      "description": "Activate or deactivate the shared default tag."
    }
  ]}
/>

| Hook | Returns |
| --- | --- |
| `useKeepAwake(tag?)` | Nothing; holds a claim while mounted |

## Platform differences

| | iOS | macOS | Android | Web |
| --- | --- | --- | --- | --- |
| Mechanism | Idle timer flag | `ProcessInfo` activity | Unavailable | Screen Wake Lock |
| Scope | Whole app | Display and system sleep | | This page |
| Refusal | Never | Never | | Rejects |

## Limits and gotchas

- **It only stops idle dimming.** The user can still lock the device, and
  it never keeps the app running in the background or changes brightness.
- **Deactivate what you activate.** Deactivating a tag that was never
  activated does nothing, and `deactivate()` without a tag releases only
  the shared default tag.
- **Web locks do not come back.** A hidden tab loses the lock and nothing
  reacquires it. Call `activate` again when the page becomes visible if
  the screen still needs it.
- **Check auto-lock on a device.** A simulator shows the flag change, but
  only hardware shows the display actually staying on.

## Examples

### Hold the screen for a timer

```tsx
import { useKeepAwake } from 'one'

function WorkoutTimer({ secondsLeft }: { secondsLeft: number }) {
  useKeepAwake('workout')
  return <span>{secondsLeft > 0 ? `${secondsLeft}s left` : 'Done'}</span>
}
```

The lock lasts as long as the timer is mounted. For work that ends while
its screen stays mounted, use `activate` and `deactivate` instead.

### Hold the screen for one job

```tsx
import { One } from 'one'

async function exportVideo(render: () => Promise<void>) {
  await One.KeepAwake.activate('export')
  try {
    await render()
  } finally {
    await One.KeepAwake.deactivate('export')
  }
}
```

The `finally` releases the tag even when the job fails, so a failed
export never leaves the display on.
