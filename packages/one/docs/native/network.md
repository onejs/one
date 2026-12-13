---
title: Network
description: Read the connection type and whether the device is online, and hear when it changes
---

`One.Network` tells you how the device is connected right now (Wi-Fi,
cellular, Ethernet, or not at all) and calls you back when that changes. On
iOS and macOS it uses `NWPathMonitor`; on Android, `ConnectivityManager`
and its network callbacks; on web, `navigator.onLine` and the `online` and
`offline` events. Linux has no implementation: `One.Network` and
`useNetworkState` are missing there.

Use it to show an offline state, hold work until a connection returns, or
save large downloads for Wi-Fi. It reports what the system knows about the
connection; it never sends a request of its own.

## Usage

```tsx
import { useNetworkState } from 'one'

function OfflineBanner() {
  const { type } = useNetworkState()
  if (type !== 'none') return null
  return <span>You're offline. Changes will sync when you reconnect.</span>
}
```

`useNetworkState` reads the state, subscribes to changes, and unsubscribes
on unmount. Check `type === 'none'` rather than `isConnected`: on iOS and macOS the
hook starts as `unknown`, with `isConnected` false, until the first reading
arrives.

## How it works

**One shared monitor.** The first `addStateListener` starts one native
monitor, and removing the last subscription stops it. Every subscriber gets
the same events.

**iOS and macOS.** A path is connected only when `NWPathMonitor` calls it satisfied;
anything else is `none`. The type is `cellular`, `wifi`, or `ethernet` from
the interface the path uses, and `unknown` for any other. Both flags are true
for every satisfied path. `getState` starts a fresh monitor, takes its first
path, and cancels it.

**Web.** A connected browser reports type `unknown`, because browser
connection types are unreliable, and both flags follow `navigator.onLine`.
Listeners fire on the window's `online` and `offline` events.

**The hook.** On iOS and macOS, `useNetworkState` starts as `unknown` with
both flags false, then reads the state and subscribes. If an event lands
before the read resolves, the event wins and the older read is dropped. On
web it starts from the current value.

## API reference

| Member | Returns |
| --- | --- |
| `getState()` | A promise of the current state |
| `addStateListener(listener)` | A subscription |
| `useNetworkState()` | The state, as React state |

`getState` and `addStateListener` live on `One.Network`; the hook is its own
export from `one`.

<PropsTable
  title="NetworkState"
  source="network/types.ts#NetworkState"
  data={[
    {
      "name": "type",
      "type": "NetworkStateType",
      "description": "The connection: none, unknown, cellular, wifi, bluetooth, ethernet, wimax, vpn, or other."
    },
    {
      "name": "isConnected",
      "type": "boolean",
      "description": "Whether the system has a connection that can reach the internet."
    },
    {
      "name": "isInternetReachable",
      "type": "boolean",
      "description": "The same as isConnected."
    }
  ]}
/>

<PropsTable
  title="NetworkStateSubscription"
  source="network/types.ts#NetworkStateSubscription"
  data={[
    {
      "name": "remove",
      "type": "() => void",
      "description": "Stop calling this listener."
    }
  ]}
/>

A listener that is not a function throws before anything starts. `getState`
rejects with `E_NETWORK_TIMEOUT` when no path arrives within five seconds.

## Platform differences

| | iOS, macOS | Web |
| --- | --- | --- |
| Source | `NWPathMonitor` | `navigator.onLine` |
| Types reported | `none`, `wifi`, `cellular`, `ethernet`, `unknown` | `none`, `unknown` |
| Hook starts at | `unknown` | The current value |

## Limits and gotchas

- **Connected is not the same as working.** A captive portal, a dead server,
  or a slow link still reads as connected. Handle request
  failures anyway, and treat this API as a hint for the interface.
- **Check `type`, not the flags, for offline.** Every platform reports
  `none` when there is no connection, while the hook's starting value on iOS
  and macOS has `isConnected` false before anything is known.
- **Later listeners hear only changes.** The native monitor sends the
  current state once, when it starts for the first subscriber. A second
  subscriber added afterwards waits for the next change, so call `getState`
  or use the hook when you need the value now.
- **Some types never appear.** `bluetooth`, `wimax`, `vpn` and `other` are
  in the type but no current platform reports them.
- **Server rendering reads offline.** Without a `navigator`, web reports
  `none`, so a server-rendered offline banner shows in the HTML until the
  page hydrates. Render network-dependent UI after mount on server-rendered
  routes.

## Examples

### Wait for a connection

```tsx
import { One } from 'one'

function whenOnline(): Promise<void> {
  return new Promise((resolve) => {
    const subscription = One.Network.addStateListener((state) => {
      if (state.type === 'none') return
      subscription.remove()
      resolve()
    })
    One.Network.getState().then((state) => {
      if (state.type === 'none') return
      subscription.remove()
      resolve()
    })
  })
}

async function sendWhenOnline(send: () => Promise<void>) {
  await whenOnline()
  await send()
}
```

The listener catches a connection that returns later, and the read covers
one that is already up. Removing the subscription twice is harmless, so
whichever answers first wins.

### Download large files on Wi-Fi only

```tsx
import { One } from 'one'

async function canDownloadLarge() {
  const { type } = await One.Network.getState()
  return type === 'wifi' || type === 'ethernet'
}

async function syncVideos(download: () => Promise<void>) {
  if (await canDownloadLarge()) {
    await download()
  }
}
```

Reading the state just before the download avoids acting on a value from
when the screen opened. On web the type is always `unknown`, so this
function never downloads there; decide separately what the browser should do.

