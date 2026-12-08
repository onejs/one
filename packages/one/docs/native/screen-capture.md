---
title: Screen Capture
description: Observe capture state, save PNGs, and block screenshots
---

`One.ScreenCapture` watches whether the screen is recorded or mirrored,
notifies after a screenshot lands, saves a PNG of the app window or one
view, and hides content from screenshots and recordings. Use it on sensitive
screens such as receipts, tickets and health data.

On iOS state comes from the scene capture state and screenshots hide
behind a secure-layer window move, with rendering through
`UIGraphicsImageRenderer`. On Android state comes from window recording
visibility on API 35+, screenshots notify through the API 34 activity
callback, prevention sets `FLAG_SECURE`, and captures copy through
`PixelCopy` on API 26+. macOS uses its own native backend. On web state
reads unspecified, prevention does nothing, and captures reject. Linux has
no implementation: `One.ScreenCapture` is missing there.

## Usage

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function useCaptureState() {
  const [captured, setCaptured] = useState(false)

  useEffect(() => {
    One.ScreenCapture.getState().then((state) => {
      setCaptured(state === 'active')
    })
    return One.ScreenCapture.addStateListener((state) => {
      setCaptured(state === 'active')
    })
  }, [])

  return captured
}
```

State is active while recorded or mirrored, inactive otherwise, and
unspecified where the platform cannot tell. The listener reports changes
after registration; the one-shot read seeds the first render.

## How it works

`getState` resolves from the active window scene and rejects without
one. The screenshot listener receives a Unix millisecond timestamp
stamped when the notification arrives, after the image is captured, so
it can audit but never prevent or redact that shot. On Android the
callback is activity-scoped: ADB and instrumentation captures do not
trigger it, and below API 34 it stays silent.

`captureWindow` saves the current app window as a PNG while the app is
foregrounded: a `file://` URI under the screen-capture cache folder,
pixel dimensions at the window's native scale, and the PNG byte size.
The PNG holds the window's rendered content only, excluding system UI
from other windows such as the status bar. It never triggers the
screenshot listener. `captureView` renders one mounted view from its
native view tag. `one` does not export a way to read a view's tag, so on
the standalone host use
`captureWindow`; with `native.reactNative: true`, get the tag from
`findNodeHandle` and set `collapsable={false}` on the view. Both captures
reject without a window, on render, encode or file failures, and below
API 26 on Android; `captureView` also rejects for an unmounted tag. Delete the file when finished.

`prevent` hides content once every held key agrees: on iOS the window
moves behind a secure layer so shots come out blank, with a black
overlay while captured; on Android the window gains `FLAG_SECURE`,
which also blanks the app switcher preview. Keys default to `default`;
prevention arms on the first held key and releases when the last key is
allowed, so overlapping screens never conflict. Allowing an unheld key
does nothing. While mounted, prefer `usePreventScreenCapture(key)`,
which prevents on mount and allows on unmount.

## API reference

<PropsTable
  title="Methods: observing"
  data={[
    {
      "name": "getState",
      "type": "() => Promise<ScreenCaptureState>",
      "description": "Active, inactive, or unspecified, right now."
    },
    {
      "name": "addStateListener",
      "type": "(onChange: (state: ScreenCaptureState) => void) => () => void",
      "description": "Hear state changes. Returns a remover."
    },
    {
      "name": "addScreenshotListener",
      "type": "(onScreenshot: (timestampMs: number) => void) => () => void",
      "description": "Hear after a screenshot. Returns a remover."
    }
  ]}
/>

<PropsTable
  title="Methods: capturing"
  data={[
    {
      "name": "captureWindow",
      "type": "() => Promise<ScreenCaptureResult>",
      "description": "Save the app window as a PNG file."
    },
    {
      "name": "captureView",
      "type": "(viewTag: number) => Promise<ScreenCaptureResult>",
      "description": "Save one mounted view subtree as a PNG file."
    }
  ]}
/>

<PropsTable
  title="Methods: preventing"
  data={[
    {
      "name": "prevent",
      "type": "(key?: string) => Promise<void>",
      "description": "Hide content. Arms on the first held key."
    },
    {
      "name": "allow",
      "type": "(key?: string) => Promise<void>",
      "description": "Release one key. Last key shows content."
    },
    {
      "name": "isPrevented",
      "type": "() => Promise<boolean>",
      "description": "Whether content hides right now."
    }
  ]}
/>

The `usePreventScreenCapture` hook is a named export from `one`.

<PropsTable
  title="Capture result"
  source="specs/OneScreenCapture.nitro.ts#ScreenCaptureResult"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The PNG file, under the capture cache folder."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Pixels at the native scale."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Pixels at the native scale."
    },
    {
      "name": "size",
      "type": "number",
      "description": "PNG file size in bytes."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| State | Scene value | API 35 plus | Unspecified |
| Shot notice | After capture | API 34 plus | Never |
| Capture | Window render | Pixel copy | Rejects |
| Prevent | Secure layer | Secure flag | No effect |

## Limits and gotchas

- **Shot notices arrive too late to redact.** The image already exists
  when the listener fires. Hide content ahead of time with prevention
  or state-driven UI.
- **Old Android stays quiet.** Below API 34 no shot notice, below 35 no
  recording state, below 26 no captures. Gate UI on API level.
- **Captures show your window only.** Status bar, alerts from other
  windows, and siblings never appear in the PNG.
- **Prevention keys compose.** Two screens holding different keys keep
  content hidden until both allow. Name keys per screen.
- **Prove on hardware.** Simulator command-line capture reads the host
  framebuffer without exercising notifications, scene state, or secure
  blanking.

## Examples

### Guard a receipt screen

```tsx
import { usePreventScreenCapture } from 'one'

function Receipt() {
  usePreventScreenCapture('receipt')
  return null
}
```

Mounting arms prevention for the receipt key and unmounting releases
it. Overlapping guarded screens hold their own keys without conflict.

### Audit screenshots

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useScreenshotAudit(log: (at: number) => void) {
  useEffect(() => {
    return One.ScreenCapture.addScreenshotListener((timestampMs) => {
      log(timestampMs)
    })
  }, [log])
}
```

The timestamp marks when the notification arrived, which trails the
capture by a small margin. Pair the log with the visible screen name
for a useful audit row.

### Share the screen as an image

```tsx
import { One } from 'one'

function ShareScreen({ share }: { share: (uri: string) => Promise<void> }) {
  async function capture() {
    const image = await One.ScreenCapture.captureWindow()
    try {
      await share(image.uri)
    } finally {
      await One.FileSystem.delete(image.uri)
    }
  }

  return (
    <button type="button" onClick={capture}>
      Share screen
    </button>
  )
}
```

The PNG is written to the cache, shared once, then deleted.
