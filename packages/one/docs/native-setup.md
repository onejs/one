---
title: "Native setup"
description: "Configure one.config.ts and build native iOS, macOS, Android, and Linux apps with One."
---

One builds iOS, macOS, Android and Linux apps from your `one.config.ts` and the same React, HTML and CSS as your web app. There is no `vite.config.ts`, `metro.config.js`, `babel.config.js` or `react-native.config.cjs`.

## Configure the app

Set the app's name in `app`, and its bundle identifiers, permissions and capabilities under `native.app`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: { defaultRenderMode: 'ssr' },
  app: { name: 'MyApp' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        teamId: 'ABCDE12345',
      },
      android: {
        applicationId: 'com.example.myapp',
      },
    },
  },
} satisfies OneProjectOptions
```

Permission prompts and capabilities are set under `native.app` too, before you build:

- `imagePicker.camera`: the camera usage description
- `speech.microphone` and `speech.recognition`: the microphone and speech recognition prompts
- `ios.faceIdUsageDescription`: the Face ID prompt
- `ios.associatedDomains`: passkeys and universal links (`['webcredentials:example.com']`)
- `notifications`: local and push notifications (`push: true`, `apsEnvironment`)
- `android.googleServicesFile`: the Firebase configuration for push on Android
- `android.playBillingPublicKey`: the Google Play Billing signing key
- `android.languageModel`: Gemini Nano through AICore
- `android.googleMapsApiKey`: your Google Maps Platform key for `UI.Map` and directions
- `android.cloudProjectNumber`: the Google Cloud project number for Play Integrity tokens from `DeviceAttestation.generateDeviceToken`

## Build and run native targets

### iOS Simulator, iOS device, and macOS

On an Apple Silicon Mac with Xcode, run `one build`. The first build of each target downloads its compiler and runtime once. Without `--outdir` the app goes to `.one/native/<target>`:

```bash
# iOS Simulator
one build --target ios-simulator --outdir ./build-ios-sim

# iOS device (needs signing: teamId)
one build --target ios --outdir ./build-ios

# macOS
one build --target macos --outdir ./build-macos
```

### Android and Linux

- **Android** (`--target android`, or `android-x86_64` for an x86_64 emulator): builds on Linux x86_64, Windows through WSL 2 or an Apple Silicon Mac, and needs the Android SDK (Android Studio's, or the one at `ANDROID_HOME`), the NDK and JDK 17, and `native.app.android` in `one.config.ts`.
- **Linux** (`--target linux`): needs the development packages for GTK 4.12 or later and libadwaita 1.4 or later, or for a Flatpak, the GNOME SDK matching the app's runtime.

## Add platform-specific UI

Start with HTML, CSS and `one/ui` controls, which work everywhere. When a screen needs a platform's own widgets, such as a SwiftUI `Form` or Compose components, put it in a platform file such as `routes/settings.ios.tsx`; imports name it without the suffix:

```tsx fileName=routes/settings.ios.tsx
import { iOS } from 'one/ios'
import { useState } from 'react'

export default function Settings() {
  const [enabled, setEnabled] = useState(true)

  return (
    <iOS.Form style={{ flex: 1 }}>
      <iOS.Section title="Notifications">
        <iOS.Toggle
          label="Allow notifications"
          isOn={enabled}
          onIsOnChange={setEnabled}
        />
      </iOS.Section>
    </iOS.Form>
  )
}
```

Run `one check --target ios` (or `android`, `macos`, `linux`, `windows`, `native`; the default is `all`) to check JSX, CSS and platform imports before you build. [Native capabilities](native.md) has the platform support table.
