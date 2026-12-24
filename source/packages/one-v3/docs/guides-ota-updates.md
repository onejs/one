---
title: "Over-the-air updates"
description: "Ship Ed25519-signed JavaScript updates to installed iOS and Android binaries with One.Updates and automatic rollback."
---

Over-the-air (OTA) updates deliver JavaScript, CSS and asset changes to installed iOS and Android release builds from your own static host or CDN, without a store review.

One embeds a signed release build's Ed25519 public key and `runtimeVersion` at compile time. At runtime, `One.Updates` checks a static `manifest.json`, verifies the detached Ed25519 signature and SHA-256 hashes before staging files to disk, starts the update with `One.Updates.reload()`, and rolls back automatically if an update fails before its first screen renders.

## What the installed app downloads

Every signed manifest includes a whole-app launch asset. With the matching binary’s module contract, the publisher can also produce a smaller asset containing changed JavaScript modules and the modules that import them. A matching binary downloads that asset and reuses its other compiled modules. Other compatible binaries use the whole-app asset. Changes to embedded DOM assets require a whole-app update. Android updates are always whole-app updates.

## 1. Generate an Ed25519 signing keypair

Release builds reject unsigned or tampered manifests. Generate one Ed25519 keypair per app (keep the private PEM in CI or release secrets, and pass the 32-byte raw public key in base64 when compiling the binary):

```bash
bun -e '
import { generateKeyPairSync } from "node:crypto"
import { writeFileSync } from "node:fs"

const { privateKey, publicKey } = generateKeyPairSync("ed25519")
writeFileSync("ota-signing-key.pem", privateKey.export({ type: "pkcs8", format: "pem" }), { mode: 0o600 })

const spki = publicKey.export({ type: "spki", format: "der" })
const rawPublicKeyBase64 = spki.subarray(spki.length - 32).toString("base64")
console.log("ONE_UPDATES_PUBLIC_KEY=" + rawPublicKeyBase64)
'
```

## 2. Configure `native.app.updates`

Set your HTTPS update host URL and `runtimeVersion` in `one.config.ts`:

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

`runtimeVersion` draws the compatibility line between JavaScript updates and compiled native binaries. A binary only downloads updates whose `runtimeVersion` and `bundleIdentifier` match its own.

To isolate internal or direct-install builds from production binaries, give them a distinct `runtimeVersion` (for example `1.0-beta`) rather than sharing a path with store builds.

## 3. Build the release binary

Pass `ONE_UPDATES_PUBLIC_KEY` (the 32-byte base64 public key from step 1) when compiling your iOS release build:

```bash
ONE_UPDATES_PUBLIC_KEY="<base64-ed25519-public-key>" one build --target ios --outdir ./dist/ios
```

The binary stores the update URL, version, verification key and module contract hash in its Info.plist. Keep `dist/ios/one-module-update-contract.json` alongside the release artifacts. The publisher uses that exact file to identify the modules compiled into this build.

For Android, pass the same key to the Android build:

```bash
ONE_UPDATES_PUBLIC_KEY="<base64-ed25519-public-key>" one build --target android --signing-key ./upload.jks
```

The APK and App Bundle carry the update URL, version and verification key in `assets/one-updates.json`.

Debug builds and builds compiled without `ONE_UPDATES_PUBLIC_KEY` have `One.Updates.isEnabled === false`. Device builds require an `https://` base URL (iOS Simulator builds also accept `http://localhost` and `http://127.0.0.1`, and `android-x86_64` emulator builds `http://localhost` and `http://127.0.0.1` through `adb reverse`, for local verification).

## 4. Publish an update

Run the publisher on an Apple Silicon Mac. `--out` must not exist yet, and `one` fetches the pinned native compiler if it is missing. `--metadata key=value` (repeatable) adds entries such as the git commit to the manifest's `metadata`.

To offer a module update, pass the contract from the binary you are updating. Omit `--contract` for a whole-app update. Add `--target android` to publish for Android binaries.

```bash
one updates publish \
  --root . \
  --out ./dist-ota \
  --signing-key ./ota-signing-key.pem \
  --contract ./dist/ios/one-module-update-contract.json
```

### Output layout and manifest format

Publishing creates a self-contained directory:

```text
dist-ota/
├── manifest.json
└── assets/
    ├── <bundle-sha256>.js
    ├── <modules-sha256>.js         # optional module update
    ├── <asset-sha256>.asset        # optional DOM assets for whole-app updates
    └── <manifest-sha256>.sig       # 64-byte raw Ed25519 signature over manifest.json
```

Beside it, `dist-ota.sourcemaps/<update id>/` holds `app.js.map`, plus `modules.js.map` for a module update. Upload them to your crash reporter, not to the update host, to symbolicate stack traces from that update.

`manifest.json` identifies the update, its target runtime and bundle ID, and its content-addressed launch asset:

```json
{
  "id": "<update-uuid>",
  "createdAt": "2026-11-23T11:55:30.000Z",
  "runtimeVersion": "1.0",
  "bundleIdentifier": "com.example.myapp",
  "format": "one-ios-source-v1",
  "launchAsset": {
    "path": "app.js",
    "hash": "ovLEgu3aMEk5e9afIdNknyPdICZy6nFwDBL49-5xxes",
    "url": "assets/ovLEgu3aMEk5e9afIdNknyPdICZy6nFwDBL49-5xxes.js"
  },
  "assets": [],
  "metadata": {
    "gitCommit": "7f0bc874cd"
  }
}
```

An Android manifest names the binary's `applicationId` in place of `bundleIdentifier`, uses the format `one-android-source-v1`, and has no `modules` or `assets`: images and other files the update imports travel inside its launch asset.

When a module update is available, `modules.contract` contains the hash of the saved contract and `modules.asset` describes the content-addressed `modules.js` file.

## 5. Host on any static CDN or Cloudflare Worker

Serve the published directory at `<url>/<platform>/<runtimeVersion>/`:

- Manifest: `GET /ios/<runtimeVersion>/manifest.json` or `GET /android/<runtimeVersion>/manifest.json` (`Cache-Control: no-cache`)
- Assets and signature: `GET /<platform>/<runtimeVersion>/assets/<file>` (`Cache-Control: public, max-age=31536000, immutable`)

Always upload everything under `assets/` first (including the `.sig` file) and promote `manifest.json` last so no client can read a manifest pointing at a missing file. Returning `404` for a missing `manifest.json` tells the client that no update is published yet.

A minimal Cloudflare Worker serving from R2 takes ~25 lines:

```ts fileName=worker.ts
const PREFIX = 'ota'

function isSafe(segment: string) {
  return /^[A-Za-z0-9._-]+$/.test(segment) && segment !== '.' && segment !== '..'
}

export default {
  async fetch(request: Request, env: { OTA_BUCKET: R2Bucket }) {
    const parts = new URL(request.url).pathname.slice(1).split('/')
    const isManifest = parts.length === 3 && parts[2] === 'manifest.json'
    const isAsset = parts.length === 4 && parts[2] === 'assets'
    if ((!isManifest && !isAsset) || !parts.every(isSafe)) {
      return new Response('not found', { status: 404 })
    }
    const obj = await env.OTA_BUCKET.get(`${PREFIX}/${parts.join('/')}`)
    if (!obj) return new Response('not found', { status: 404 })

    const headers = new Headers()
    obj.writeHttpMetadata(headers)
    headers.set('content-type', isManifest ? 'application/json' : 'application/octet-stream')
    headers.set('cache-control', isManifest ? 'no-cache' : 'public, max-age=31536000, immutable')
    return new Response(obj.body, { headers })
  },
}
```

## 6. Check, fetch, and reload in your app

Check on launch and when the app returns to the foreground, show that an update is ready, and let the user start the download and the same-process reload:

```tsx fileName=hooks/useAppUpdates.ts
import { One } from 'one'
import { useEffect, useState } from 'react'

export function useAppUpdates() {
  const [available, setAvailable] = useState(false)
  const [updating, setUpdating] = useState(false)

  useEffect(() => {
    if (!One.Updates.isEnabled) return

    let lastCheck = 0
    const check = async () => {
      if (Date.now() - lastCheck < 5000) return
      lastCheck = Date.now()
      try {
        if (One.Updates.getStaged()) {
          setAvailable(true)
          return
        }
        const res = await One.Updates.check()
        if (res.type === 'available') setAvailable(true)
      } catch {
        // offline or server unreachable
      }
    }

    void check()
    return One.AppState.subscribe((state) => {
      if (state === 'active') void check()
    })
  }, [])

  async function applyUpdate() {
    if (!One.Updates.isEnabled || updating) return
    setUpdating(true)
    try {
      const staged = One.Updates.getStaged()
      if (!staged) {
        const fetched = await One.Updates.fetch()
        if (fetched.type !== 'fetched') return
      }
      await One.Updates.reload()
    } finally {
      setUpdating(false)
    }
  }

  return { available, updating, applyUpdate }
}
```

If you prefer silent background staging, call `One.Updates.fetch()` on launch and let the staged update activate automatically on the next cold start. See the [Updates API reference](native/updates.md) for `getStaged()`, `addStagedListener()`, metadata reads, and error codes.

## 7. Security, launch confirmation, and rollback

Every download goes through three checks before it can run:

1. **Manifest signature**: The launcher downloads `assets/<sha256(manifest)>.sig` and verifies the Ed25519 signature over the exact manifest bytes against the embedded public key. It also confirms that `runtimeVersion` and `bundleIdentifier` (Android: `applicationId`) match the installed binary and that `createdAt` is newer than the active bundle.
2. **Content hashes**: Every asset's SHA-256 hash is verified against the signed manifest before files are staged into Application Support (Android: the app's files directory). A single flipped byte rejects the update and leaves nothing staged.
3. **Launch confirmation.** The launcher records a trial before starting an unproven update. Once the first route renders, One marks the launch successful. If the process exits before confirmation, the next launch selects a previous proven update or the embedded app. A module update that fails to load is marked failed.

After a healthy launch, One retains the active update, the previous proven fallback, and the newest staged update, pruning older files automatically.

## 8. What is safe to ship over the air

JavaScript changes to screens, layouts, shared modules and JS dependencies can ship over the air. Ship a new binary for native code, permissions, entitlements, app icons, launch screens or a native runtime upgrade.

Whenever you ship a new native binary with native changes, bump `native.app.updates.runtimeVersion` so older installed binaries never download JavaScript that depends on native APIs they do not have.

For Google Play distribution, keep updates within the [Device and Network Abuse policy](https://support.google.com/googleplay/android-developer/answer/9888379), which allows JavaScript running in a virtual machine that does not change the app's core purpose. For App Store distribution, keep over-the-air updates within Apple's [Program License Agreement 3.3.1(B)](https://developer.apple.com/support/terms/apple-developer-program-license-agreement/) and [App Review Guideline 2.5.2](https://developer.apple.com/app-store/review/guidelines/#software-requirements) (bug fixes, copy, styling, and existing-screen improvements that do not change the app's primary purpose).

## Platform support

The publisher targets iOS and Android release builds. On iOS `One.Updates.reload()` restarts the runtime in the same process; on Android it restarts the app process, which launches the staged update. On macOS `One.Updates.isEnabled` is `false`. On the web it is `false` too, and `One.Updates.reload()` reloads the page.
