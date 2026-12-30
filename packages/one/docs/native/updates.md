---
title: "Updates"
description: "API reference for One.Updates: check, fetch, stage, and reload Ed25519-signed iOS and Android updates with automatic rollback."
---

`One.Updates` tells you which update is running and lets iOS and Android release builds check for, download, stage and reload Ed25519-signed JavaScript and asset updates from your own static host or CDN. On macOS `isEnabled` is `false` and the calls reject. On web and Linux `reload()` reloads the page and the other calls reject.

For key generation, build setup, publishing, module contracts, and CDN hosting, read the [Over-the-air updates guide](../guides-ota-updates.md).

## Quick start

Configure `native.app.updates` in `one.config.ts` and compile your iOS release build with `ONE_UPDATES_PUBLIC_KEY` set to your 32-byte base64 Ed25519 public key:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      updates: {
        url: 'https://updates.example.com',
        runtimeVersion: '1.0',
      },
      ios: { bundleId: 'com.example.myapp' },
    },
  },
} satisfies OneProjectOptions
```

Fetch updates in the background so they apply on the next cold start, or call `One.Updates.reload()` to switch in the same process:

```tsx
import { One } from 'one'
import { useEffect } from 'react'

export function useDownloadUpdates() {
  useEffect(() => {
    if (!One.Updates.isEnabled) return
    void One.Updates.fetch().catch(() => {})
  }, [])
}
```

## Runtime behavior

| Aspect | Behavior |
| --- | --- |
| Offline-first launch | Before app JavaScript boots, the native launcher selects the newest complete, non-failed candidate by `createdAt` from Application Support without hitting the network. Every binary also has a build-time embedded identity so it always starts offline. |
| Ed25519 + SHA-256 verification | `check()` and `fetch()` verify the detached Ed25519 signature over the exact manifest bytes against the binary's embedded public key, check that `runtimeVersion` and `bundleIdentifier` match, and verify every downloaded file's SHA-256 hash before staging. A `404` or older/mismatched manifest resolves `{ type: 'none' }`. |
| Module updates | A binary whose embedded contract matches the signed manifest’s `modules.contract` loads changed modules over the compiled app. Other compatible binaries load the whole-app launch asset. |
| Reload | On iOS `One.Updates.reload()` destroys and recreates the embedded Bun runtime in the same process and boots the newest staged update. On Android it restarts the app process, which boots the newest staged update. |
| Automatic rollback | One confirms a trial update after its first route renders. If it throws before that, the app reloads at once into the previous proven update or the embedded binary. If the process exits first, the next cold launch does the same. |
| Retention | After a healthy launch, One keeps the active update, the previous fallback candidate, and the newest staged update, pruning older files automatically. |
| Disabled builds | In debug builds or builds compiled without `updates.url` and `ONE_UPDATES_PUBLIC_KEY`, `isEnabled` is `false` and `check()`, `fetch()`, and `reload()` reject with `E_UPDATES_DISABLED`. |

## API reference

### Properties

All properties are fixed for the lifetime of the current runtime and refresh after `One.Updates.reload()`.

| Property | Type | Description |
| --- | --- | --- |
| `isEnabled` | `boolean` | `true` when this binary has a valid update URL, runtime version, and embedded Ed25519 public key |
| `runtimeVersion` | `string \| null` | Configured runtime version for this binary, or `null` when disabled |
| `updateId` | `string \| null` | Running update ID (or the build-time embedded ID on an embedded launch) |
| `isEmbeddedLaunch` | `boolean` | `true` on an embedded launch with no running update manifest |
| `createdAt` | `Date \| null` | Publish timestamp of the running update, or build timestamp on an embedded launch |
| `manifest` | `UpdateManifest \| null` | Running update manifest, or `null` on an embedded launch |

### Methods

| Function | Signature | Description |
| --- | --- | --- |
| `check()` | `() => Promise<UpdatesCheckResult>` | Fetches and verifies `<url>/ios/<runtimeVersion>/manifest.json` and its `.sig` file without downloading the bundle. Resolves `{ type: 'available', manifest }` or `{ type: 'none' }`. |
| `fetch()` | `() => Promise<UpdatesFetchResult>` | Verifies the manifest, downloads changed assets, checks every SHA-256 hash, and stages the update on disk. Resolves `{ type: 'fetched', manifest }` or `{ type: 'none' }`. Concurrent calls share the in-flight download. |
| `getStaged()` | `() => UpdateManifest \| null` | Synchronously returns the newest staged update waiting to activate, or `null` when nothing newer than the running state is staged. |
| `addStagedListener(fn)` | `(listener: (staged: UpdateManifest \| null) => void) => UpdatesStagedSubscription` | Subscribes to changes when an update finishes staging or clears. Call `subscription.remove()` to unsubscribe. |
| `reload()` | `() => Promise<void>` | Restarts the embedded JS runtime in the same process on the newest staged update (or reloads the page on web). |

### Types

```ts
export interface UpdateAsset {
  hash: string // base64url SHA-256 of the file bytes
  url: string  // content-addressed path relative to manifest.json
  path: string // relative destination path inside the update directory
}

export type UpdateMetadataValue = string | number | boolean

export interface UpdateManifest {
  id: string
  createdAt: string // ISO 8601 ordering key
  runtimeVersion: string
  launchAsset: UpdateAsset
  assets: UpdateAsset[]
  modules?: { contract: string; asset: UpdateAsset }
  metadata: Record<string, UpdateMetadataValue>
}

export type UpdatesCheckResult =
  | { type: 'available'; manifest: UpdateManifest }
  | { type: 'none' }

export type UpdatesFetchResult =
  | { type: 'fetched'; manifest: UpdateManifest }
  | { type: 'none' }

export interface UpdatesStagedSubscription {
  remove(): void
}
```

### Error codes

| Error code | Meaning |
| --- | --- |
| `E_UPDATES_DISABLED` | Debug build, missing `native.app.updates.url`, or missing `ONE_UPDATES_PUBLIC_KEY` |
| `E_UPDATES_CHECK` | Network failure, non-200/404 response, or invalid manifest/signature during `check()` |
| `E_UPDATES_FETCH` | Download error, signature failure, or SHA-256 content mismatch during `fetch()` |
| `E_UPDATES_RELOAD` | Reload rejected or already in progress |

## Platform support

| | iOS | Android | macOS | Web and Linux |
| --- | --- | --- | --- | --- |
| `isEnabled` | `true` in configured release builds | `true` in builds with `ONE_UPDATES_PUBLIC_KEY` | `false` | `false` |
| Storage | Application Support (`one-v3-updates/`) | Files directory (`one-v3-updates/`) | None | None |
| `reload()` | Same-process runtime restart | App process restart | Rejects | `window.location.reload()` |
| `check()` and `fetch()` | Verify Ed25519 and SHA-256 | Verify Ed25519 and SHA-256 | Reject | Reject |
| Module updates | Yes | No, whole-app updates | No | No |

## Examples

### Download on launch and resume

```tsx
import { One } from 'one'
import { useEffect } from 'react'

let inflight: Promise<unknown> | null = null

function downloadInBackground() {
  inflight ??= One.Updates.fetch()
    .catch(() => null)
    .finally(() => {
      inflight = null
    })
}

export function useUpdatesOnResume() {
  useEffect(() => {
    if (!One.Updates.isEnabled) return
    downloadInBackground()
    return One.AppState.subscribe((state) => {
      if (state === 'active') downloadInBackground()
    })
  }, [])
}
```

### Prompt to reload when an update is staged

```tsx
import { One } from 'one'
import * as UI from 'one/ui'
import { useEffect, useState } from 'react'

export function UpdateReadyBanner() {
  const [staged, setStaged] = useState(() => One.Updates.getStaged())

  useEffect(() => {
    const sub = One.Updates.addStagedListener(setStaged)
    return () => sub.remove()
  }, [])

  if (!staged) return null
  const note = staged.metadata.message
  return (
    <UI.Button onClick={() => void One.Updates.reload()}>
      {typeof note === 'string' ? `Update: ${note}` : 'Update and Reload'}
    </UI.Button>
  )
}
```

### Show running update metadata in Settings

```tsx
import { One } from 'one'

export function VersionRow() {
  const { isEnabled, isEmbeddedLaunch, runtimeVersion, updateId, createdAt, manifest } = One.Updates
  const commit = typeof manifest?.metadata.gitCommit === 'string'
    ? manifest.metadata.gitCommit.slice(0, 7)
    : null
  const source = !isEnabled
    ? 'updates disabled'
    : isEmbeddedLaunch
      ? 'embedded'
      : `OTA ${commit ?? updateId?.slice(0, 8)}`

  return (
    <p>
      {runtimeVersion ?? 'dev'} · {source} · {createdAt?.toLocaleDateString() ?? ''}
    </p>
  )
}
```
