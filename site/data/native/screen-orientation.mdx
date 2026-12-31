---
title: Screen Orientation
description: Read, lock, and watch the interface orientation
---

`One.ScreenOrientation` reads the orientation your app's window actually
uses, requests a portrait or landscape lock while a screen needs one, and
reports changes. These values describe the interface, which can differ
from the physical device orientation when rotation lock is on.

On iOS it reads `effectiveGeometry` and requests geometry updates on the
active window scene. On Android it follows the activity's window and
display rotation. On web it reads `screen.orientation` and locks
through the browser API. On macOS `getOrientation` resolves `unknown`,
`lock` and `unlock` reject, and `addChangeListener` throws. Linux
and Windows have no `One.ScreenOrientation`.

## Usage

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useLandscape() {
  useEffect(() => {
    One.ScreenOrientation.lock('landscapeLeft')
    return () => {
      void One.ScreenOrientation.unlock()
    }
  }, [])
}
```

Lock when the screen mounts and unlock when it unmounts, so the lock
applies only to that screen.

## How it works

`getOrientation` returns portrait, portrait upside down, landscape left,
landscape right, or unknown. `lock` takes the four concrete orientations
or `landscape`, which lets the platform pick a side, and resolves with
the orientation once the window reports a match. `unlock` releases the
request and restores manifest behavior, resolving with the current
orientation. The change listener fires only when the effective interface
orientation changes; remove it when its owner unmounts.

On iOS the request goes to the active window scene on the main thread.
Without an active scene the call rejects with
`E_SCREEN_ORIENTATION_SCENE`. The manifest bounds what iOS may use: set
`native.app.orientation` to `'default'` to allow both portrait and
landscape, since a `'portrait'` or `'landscape'` app limits runtime
requests, and an
orientation outside the manifest or window rejects with
`E_SCREEN_ORIENTATION_UNSUPPORTED`. If the scene never reaches the
requested orientation, the call rejects with
`E_SCREEN_ORIENTATION_TIMEOUT` after ten seconds.

On Android, set `native.app.orientation` to `'default'` to allow both
axes. A portrait or landscape manifest limits locks to that axis. A lock
resolves when the activity displays the requested orientation. Android
can ignore a request in a split window or on a large display. After ten
seconds One restores the previous setting and rejects the lock with
`E_SCREEN_ORIENTATION_TIMEOUT`. A request outside the manifest or a
superseded lock rejects with `E_SCREEN_ORIENTATION_UNSUPPORTED`. Without
an active window, reads and requests reject with
`E_SCREEN_ORIENTATION_SCENE`. Unlock restores the manifest setting and
returns the current orientation. Subscribe to follow later changes.

On web, primary portrait and landscape map to portrait and
landscape left, secondary values to the upside-down and right variants,
and changes follow the orientation change event. Browser locks reject
when unsupported, blocked by fullscreen policy, or unreached, and unlock
rejects when the browser lacks it. Server rendering resolves unknown for
reads, locks, and unlocks, and listeners return an inert remover.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getOrientation",
      "type": "() => Promise<ScreenOrientationValue>",
      "description": "The current interface orientation."
    },
    {
      "name": "lock",
      "type": "(orientation: ScreenOrientationLock) => Promise<ScreenOrientationValue>",
      "description": "Request an orientation. Resolves once it matches."
    },
    {
      "name": "unlock",
      "type": "() => Promise<ScreenOrientationValue>",
      "description": "Release the lock. Resolves with the current value."
    },
    {
      "name": "addChangeListener",
      "type": "(onChange: (orientation: ScreenOrientationValue) => void) => () => void",
      "description": "Hear effective changes. Returns a remover."
    }
  ]}
/>

The value is `unknown`, `portrait`, `portraitUpsideDown`, `landscapeLeft`,
or `landscapeRight`. The lock adds `landscape` for either landscape side.

## Platform differences

| | iOS | Web |
| --- | --- | --- |
| Source | Window scene | `screen.orientation` |
| Lock | Scene geometry request | Browser lock |
| Manifest | Bounds requests | None |
| Timeout | Ten seconds | Browser decides |

## Limits and gotchas

- **Interface is not device orientation.** Rotation lock and the manifest
  can hold the interface still while the device turns. Read this API for
  layout, not for compass-style input.
- **The manifest bounds iOS locks.** A portrait-only manifest rejects
  landscape requests. Set `native.app.orientation: 'default'` before
  offering rotation.
- **Locks need an active scene.** Background or sceneless calls reject
  with `E_SCREEN_ORIENTATION_SCENE` on iOS.
- **Always unlock.** A lock outlives the screen that set it. Release it
  in the unmount cleanup.
- **Web locks can refuse.** Fullscreen policy and missing support reject
  the promise; treat a lock as a request, not a guarantee.

## Examples

### Show a landscape video screen

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useVideoOrientation() {
  useEffect(() => {
    async function prefer() {
      try {
        await One.ScreenOrientation.lock('landscape')
      } catch {
        // stay in whatever orientation the device allows
      }
    }
    prefer()
    return () => {
      void One.ScreenOrientation.unlock()
    }
  }, [])
}
```

`landscape` lets the platform pick the side that matches how the viewer
holds the device. A rejected lock falls back to the current orientation
instead of breaking the screen.

### Mirror the orientation in UI

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function OrientationLabel() {
  const [orientation, setOrientation] = useState('unknown')

  useEffect(() => {
    One.ScreenOrientation.getOrientation().then(setOrientation)
    return One.ScreenOrientation.addChangeListener(setOrientation)
  }, [])

  return <span>Interface: {orientation}</span>
}
```

The initial read seeds the state before the first change arrives, and
the listener's remover doubles as the effect cleanup. The listener fires
only on effective changes, so renders stay quiet otherwise.
