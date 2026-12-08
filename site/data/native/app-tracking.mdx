---
title: App Tracking
description: Request and inspect iOS App Tracking Transparency permission
---

`One.AppTracking` reads the App Tracking Transparency status and makes the
one-time permission request. Use it before tracking people across other
companies' apps or websites.

On iOS it calls `ATTrackingManager`. On Android and web both methods return
`'denied'`.

## Usage

```tsx
import { One } from 'one'

const before = One.AppTracking.getPermissionStatus()
if (before === 'notDetermined') {
  const after = await One.AppTracking.requestPermission()
  if (after === 'authorized') {
    // start the tracking-dependent feature
  }
}
```

The status is `'notDetermined'`, `'restricted'`, `'denied'`, or
`'authorized'`. Once the person has decided, a request returns the current
status without prompting.

## How it works

Set a non-empty `NSUserTrackingUsageDescription` through
`native.app.ios.infoPlist` before building; without it the request rejects
with `E_APP_TRACKING_MANIFEST`. Concurrent calls share one request. The
system prompts only while the app is active and no other permission prompt
is showing. A request from an inactive app rejects with
`E_APP_TRACKING_INACTIVE`. If iOS dismisses the prompt without a choice, the
request resolves `'notDetermined'`; ask again once the app is active and
other prompts have closed.

## API reference

<PropsTable
  title="Methods"
  source="specs/OneAppTracking.nitro.ts#OneAppTracking"
  data={[
    {
      "name": "getPermissionStatus",
      "type": "() => AppTrackingPermissionStatus",
      "description": "The tracking status, without prompting."
    },
    {
      "name": "requestPermission",
      "type": "() => Promise<AppTrackingPermissionStatus>",
      "description": "Ask once. Resolves with the resulting status."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Source | `ATTrackingManager` | None | None |
| Status | Four states | Denied | Denied |
| Prompt | Once | Never | Never |

## Limits and gotchas

- **The prompt shows once.** After a decision the request returns the
  status without prompting. To change a denial, send people to Settings
  (`One.openSettings()`).
- **Ask while active and alone.** A request from the background rejects,
  and another permission prompt on screen suppresses this one. Ask for one
  permission at a time.
- **`'notDetermined'` can come back.** A prompt dismissed without a choice
  resolves `'notDetermined'`. Ask again later, not in a loop.
- **The usage string is required.** An empty or missing description rejects
  every request before anything prompts.

## Examples

### Gate an analytics SDK

```tsx
import { One } from 'one'

async function enableTracking(start: () => void) {
  if (One.AppTracking.getPermissionStatus() !== 'notDetermined') return
  const status = await One.AppTracking.requestPermission()
  if (status === 'authorized') start()
}
```

The check skips people who already decided, and only an explicit grant
starts the SDK.

### Explain before asking

```tsx
import { useState } from 'react'
import { One } from 'one'

function TrackingPrimer({ onDone }: { onDone: () => void }) {
  const [asked, setAsked] = useState(false)

  async function ask() {
    setAsked(true)
    await One.AppTracking.requestPermission()
    onDone()
  }

  if (asked) return null
  return (
    <>
      <span>Personalized ads support free features. You can change this in Settings.</span>
      <button type="button" onClick={ask}>Continue</button>
    </>
  )
}
```

A screen of your own before the system prompt is the one place to explain
why you ask. The component hides itself once the request settles.
