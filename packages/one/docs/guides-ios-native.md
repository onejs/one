---
title: "iOS apps"
description: "Configure one.config.ts, compile iOS Simulator and device binaries with one build, and set up widgets, Live Activities, App Intents, and Share Extensions."
---

`one build` compiles iOS Simulator and device apps from your `one.config.ts` with Bun and One's shared C++ and Swift core. There is no CocoaPods, `react-native.config.cjs`, Vite or Metro config to keep.

## Prerequisites

- An Apple Silicon Mac with Xcode
- An Apple Developer Program team ID (`native.app.ios.teamId`) for physical device and App Store / TestFlight distribution

## Configure `native.app.ios`

Set your app metadata, icons, launch screen, permissions, and signing team in `one.config.ts`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: { defaultRenderMode: 'ssr' },
  app: {
    name: 'MyApp',
    scheme: 'myapp',
    icon: {
      source: './public/app-icon.png',
      backgroundColor: '#000000',
    },
  },
  native: {
    app: {
      splash: {
        source: './public/splash.png',
        backgroundColor: '#000000',
        width: 200,
      },
      notifications: {
        push: true,
        apsEnvironment: 'production',
      },
      imagePicker: {
        camera: 'Take profile photos.',
      },
      ios: {
        bundleId: 'com.example.myapp',
        teamId: 'ABCDE12345',
        usesNonExemptEncryption: false,
        faceIdUsageDescription: 'Unlock saved items with Face ID.',
        associatedDomains: ['webcredentials:example.com', 'applinks:example.com'],
      },
    },
  },
} satisfies OneProjectOptions
```

Use [native development](one-dev.md#native-development) to open an app in the simulator and see edits as you save.

## Build for simulator or device

Run `one check --target ios` first to verify portable JSX, CSS, and imports, then build with `one build`:

```bash
# iOS Simulator
one build --target ios-simulator --outdir ./build-ios-sim

# iOS Device (signed for device / TestFlight / App Store)
one build --target ios --outdir ./build-ios-device
```

To run automated `*.one.test.ts` suites against a booted iOS Simulator:

```bash
one test --target ios --device <UDID> --app './build-ios-sim/My App.app'
```

## Release to a device or the App Store

`one release ios` builds and signs the device app. Set `native.app.ios.teamId` (or pass `--team-id`) for archives and uploads. Give each upload a new `--build-number`.

For direct installation and `one dev --target ios`, One searches `~/Library/Developer/Xcode/UserData/Provisioning Profiles` and `~/Library/MobileDevice/Provisioning Profiles` for an unexpired development profile covering the device, bundle ID and configured team. An exact app ID takes precedence over a wildcard, then the latest expiry wins. One uses the profile’s team if you omit it. Override the choice with `--provisioning-profile <file>`.

```bash
# install on a paired iPhone with a development profile
one release ios --build-number 1 --install-device <UDID>

# archive, or archive and export an App Store package
one release ios --build-number 12 --archive-only
one release ios --build-number 12 --export-only

# archive, export and upload to App Store Connect
one release ios --build-number 12 --upload
```

Uploads are for internal TestFlight testing unless you add `--app-store`. Export and upload read an App Store Connect API key from `APPLE_API_KEY_FILE`, `APPLE_API_KEY` and `APPLE_API_ISSUER`. Pass `--device-app` to release an app you already built.

## Widgets and Live Activities

Configure `native.app.ios.widgets` in `one.config.ts` to compile a WidgetKit extension and ActivityKit Live Activity sharing an App Group with the host app:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        widgets: {
          appGroup: 'group.com.example.myapp',
          kind: 'MyAppStatus',
          displayName: 'Status',
          description: 'Shows the latest status.',
          families: ['systemSmall', 'systemMedium', 'accessoryCircular', 'accessoryRectangular'],
        },
      },
    },
  },
} satisfies OneProjectOptions
```

Update widget payloads or serialized `WidgetUI` layouts from JavaScript without running a JS runtime inside the extension:

```tsx
import { LiveActivities, Widgets } from 'one/widgets'

await Widgets.write({ title: 'Order', value: '2 of 3', subtitle: 'On the way' })
const id = await LiveActivities.start('Order', { status: 'Preparing', value: '1 of 3' })
await LiveActivities.update(id, { status: 'On the way', value: '2 of 3' })
await LiveActivities.end(id)
```

Interactive widget buttons (`WidgetUI.Button`) dispatch `AppIntent` actions into the shared App Group, read in app code via `Widgets.claimActions()` and `Widgets.onAction(...)`.

## Siri and App Intents

Declare `native.app.ios.appIntents.actions` in `one.config.ts` and register each handler at module scope in the file `setupFile.native` names:

```ts
import { One } from 'one'

One.AppIntents.defineAction('log-water', async (text) => {
  return `Logged ${text || '250ml'}.`
})
```

## Share Extension

Declare `native.app.ios.shareExtension` in `one.config.ts` with your shared `appGroup`, `principalClass`, Swift `sources`, and accepted item types. Read queued submissions in the main app via `One.ShareTarget.getDrafts(appGroup)` and `One.ShareTarget.discardDraft(appGroup, id)`. See [Native capabilities](native.md#ios-share-extension).

## Profiling and debugging on iOS

- Press **Cmd+D** in the simulator, or tap with four fingers, to open the dev menu: Feedback, a performance profile, the performance overlay, Reload, Render Highlights and recent sync and slow renders. A four-finger double tap reloads.
- Turn on Render Highlights (red marks a synchronous commit that blocks input) and use `One.Profiler` to find slow renders, and move heavy computation into `'use background'` functions. See [Dev tools, profiling, and concurrency](dev-tools.md).
