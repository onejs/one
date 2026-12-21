---
title: Storage
description: The app's synchronous key-value store, backed by a crash-safe log on iOS and macOS
---

`One.Storage` is the app's key-value store: string keys, string values, and
every call synchronous, with the same method names as the web's
`localStorage`. Use it for settings, small caches, and app state you want
back on the next launch.

On iOS and macOS it is a C++ engine that keeps every entry in memory and
records each write in a memory-mapped log, so reads cost a lookup and writes
survive a crash. On Android it is a private `SharedPreferences` file, written
to disk before each call returns. On web and Linux it is `localStorage`. For secrets use
[Secure Store](secure-store.md); for structured or large data, or for
several separate stores, use [Database](database.md).

## Usage

```tsx
import { useState } from 'react'
import { One } from 'one'
import * as UI from 'one/ui'

function DarkModeSetting() {
  const [dark, setDark] = useState(() => One.Storage.getItem('theme') === 'dark')
  return (
    <UI.Switch.Root
      checked={dark}
      onCheckedChange={(next) => {
        setDark(next)
        One.Storage.setItem('theme', next ? 'dark' : 'light')
      }}
    ><UI.Switch.Thumb /></UI.Switch.Root>
  )
}
```

Because reads are synchronous, the saved value is there on the first render,
with no loading state and no flash of the default.

On the web the store is the browser's `localStorage`, which a prerender does
not have. Give a route that reads it while rendering a `+spa` suffix so it
renders in the browser.

## How it works

**The Apple engine.** On iOS and macOS the store is a C++ module called
straight from JavaScript. Its log lives in a `One` folder under the app's
Application Support folder, private to the app.

**Reads.** The first call replays the log once and builds a map of every
key to where its value sits in the mapped file. After that a read is a
lookup and a copy out of memory; it never waits on the disk.

**Writes.** A write appends one record to the log through the memory map,
with no system call. The mapped pages belong to the operating system, so once
`setItem` returns, the value survives the app crashing. Each record's type
byte is written after its body, so a crash mid-write leaves either the whole
record or nothing, and the next launch replays up to the last whole one.

**Compaction.** When the log fills, it is rewritten as a snapshot of the live
entries if at least half of it is dead, or doubled otherwise. The snapshot is
written to a temporary file, synced, and renamed over the log, so a crash
during compaction leaves one complete log or the other.

**Android.** Each key is an entry in the `one.storage` preferences file,
committed to disk before `setItem` or `removeItem` returns.

**Web and Linux.** Each key is stored in `localStorage` with a `One.Storage.`
prefix, so `getAllKeys` lists only this store's entries.

**Failed writes.** When `setItem` or `removeItem` throws, treat the change as
unsaved: reads in the same session may already return it, but it may not
survive a restart. The error doesn't say why the write failed, and Android's
store can't tell a full disk from other failures. Keep the source of anything
you can't afford to lose until a later write succeeds.

## API reference

| Method | Returns |
| --- | --- |
| `getItem(key)` | The value, or null |
| `setItem(key, value)` | Nothing |
| `removeItem(key)` | Nothing |
| `getAllKeys()` | Every key in the store |

## Platform differences

| | iOS and macOS | Android | Web and Linux |
| --- | --- | --- | --- |
| Engine | C++ log | `SharedPreferences` | `localStorage` |
| Folder | Application Support | App preferences | The runtime's |
| Crash safe | Once the call returns | Once the call returns | Up to the runtime |

## Limits and gotchas

- **Strings only.** Values must be strings, the empty string included, and
  keys must be non-empty strings. Anything else throws, with no coercion.
  Store objects with `JSON.stringify`.
- **One store per app.** There is no namespace and no clear method; every
  caller shares the same keys. Prefix keys by feature, or use
  `Database.openKeyValue` for a store of your own.
- **Everything stays in memory.** The whole store is held in memory while the app
  runs. Keep it to settings and small values, and put large or growing data
  in [Database](database.md).
- **Not encrypted.** Values sit in a plain file in the app's private folder.
  Tokens and passwords belong in [Secure Store](secure-store.md).
- **Not shared with extensions.** Widgets and other app extensions run in
  their own process and cannot read this store.

## Examples

### Save an object

```tsx
import { One } from 'one'

type Filters = { sort: 'new' | 'top'; tags: string[] }

const defaults: Filters = { sort: 'new', tags: [] }

function loadFilters(): Filters {
  const saved = One.Storage.getItem('feed.filters')
  return saved ? { ...defaults, ...JSON.parse(saved) } : defaults
}

function saveFilters(filters: Filters) {
  One.Storage.setItem('feed.filters', JSON.stringify(filters))
}
```

Spreading over defaults keeps older saved data working when you add a field.
The `feed.` prefix keeps this feature's keys apart from others.

### Show onboarding once

```tsx
import { useState } from 'react'
import { One } from 'one'

function Welcome({ children }: { children: React.ReactNode }) {
  const [seen, setSeen] = useState(() => One.Storage.getItem('onboarding.done') !== null)
  if (seen) return <>{children}</>
  return (
    <div>
      <span>Welcome</span>
      <button type="button" onClick={() => {
          One.Storage.setItem('onboarding.done', '1')
          setSeen(true)
        }}>Get started</button>
    </div>
  )
}
```

The check runs during the first render, so people who finished onboarding
never see it flash before the app.
