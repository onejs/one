---
title: "Android builds"
description: "Build, sign and ship an Android app with the installed CLI, use built-in Compose controls, and configure App Links."
---

`one build --target android` compiles the same React, HTML and CSS into an Android app that draws with One's shared C++ layout, CSS and rendering core and uses Material 3 and Jetpack Compose controls. There is no Metro, Babel or `react-native-web` step.

## Prerequisites

- Linux on `x86_64`, Windows 10 or 11 through WSL 2, or an Apple Silicon Mac on macOS 13 or later
- The Android SDK at `ANDROID_HOME`, with command-line tools, build-tools 37.0.0, the `android-37.0` platform and the NDK
- `java` on your `PATH`
- An emulator or a USB-debugging device that `adb devices` lists

On a Mac, the build compiles your app's program inside a small Linux virtual machine that macOS starts for that one step, with no Docker or other setup. An `android-x86_64` build on a Mac runs that step through Rosetta.

On Windows, install One, the JDK and the Linux Android SDK inside your WSL 2 distribution and build there. Android Studio's emulator runs on Windows, so install the APK from Windows with `adb install`, reading it through `\\wsl.localhost\<distribution>\...`.

## Configure `native.app.android`

Set your application ID, URL scheme, icon and splash screen in `one.config.ts`.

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
      imagePicker: {
        camera: 'Take profile photos.',
      },
      android: {
        applicationId: 'com.example.myapp',
      },
    },
  },
} satisfies OneProjectOptions
```

`applicationId` is the package name. Passkeys and App Links use it too.

## Build, check and test

Run `one check --target android` to catch browser-only CSS, DOM globals and iOS-only imports, then build:

```bash
one check --target android

# a phone or arm64 emulator
one build --target android --outdir ./build-android

# an x86_64 emulator
one build --target android-x86_64 --outdir ./build-android-x86
```

The installed CLI downloads the release's prebuilt Android runtime for the target. It compiles app-authored Kotlin modules, Compose views and `.kt` routes against that runtime with Gradle, which it downloads on first use. Firebase push and the on-device language model require building the app and its Android host together from source.

Without a signing key the build writes `./build-android/android/app.apk` (or `./build-android/android-x86_64/app.apk`), signed with a debug key it generates and keeps in the output directory so later builds update the installed app. Set `ONE_SERVER_URL` to your HTTPS origin when you build so loaders and API calls reach your server.

## Release builds and Google Play

Pass your keystore (JKS or PKCS12) with `--signing-key` to sign a release. The build writes `app.apk` and the Play upload bundle `app.aab`, both signed with that key:

```bash
export ONE_ANDROID_KEYSTORE_PASSWORD=...
one build --target android --signing-key ./upload.jks --version 1.4.0 --build-number 42
```

| Variable | Use |
| --- | --- |
| `ONE_ANDROID_KEYSTORE_PASSWORD` | The keystore password (required with `--signing-key`) |
| `ONE_ANDROID_KEY_ALIAS` | The key to sign with, when the keystore holds more than one |
| `ONE_ANDROID_KEY_PASSWORD` | The key password, when it differs from the keystore password |

`--version` sets `versionName` and `--build-number` sets `versionCode`, overriding `app.version` and `native.app.android.versionCode`. Google Play needs a higher `versionCode` for every upload. Upload `app.aab` in the Play Console with Play App Signing, which re-signs the installed app with Google's app signing key, so list that key's SHA-256 fingerprint (Play Console, App integrity) in `assetlinks.json` for App Links and passkeys. Native libraries stay uncompressed and 16 KB aligned in both files.

Ship JavaScript changes between Play releases with [over-the-air updates](guides-ota-updates.md).

Run `*.one.test.ts` suites on a device or emulator with `one test`:

```bash
one test --target android --device <ADB_SERIAL> --bundle-id com.example.myapp --app ./build-android/android/app.apk
```

Add `--fps` to record frame rate, p95 frame time, and CPU metrics during test interactions.

## Material 3 and Jetpack Compose UI

Shared `UI.*` controls use Android's own on Android: `Switch`, `Slider`, `Toggle`, `Progress`, and `Spinner` render native Material 3 controls, `Dialog.Root presentation="adaptive"` uses Material dialogs and bottom sheets with up to three detents, `Menu` and `ContextMenu` use `PopupMenu`, `Tabs` uses `TabLayout`, `Tooltip` supports long-press touch tooltips, text selection opens the native floating `ActionMode` (`Copy`, `Select All`, `Share`), and `UI.Glass` renders a solid Material 3 `surfaceContainer` matching the system light or dark theme.

When an Android screen should use Jetpack Compose widgets directly, put them in an `.android.tsx` file and import it without the suffix:

```tsx fileName=components/NotificationCard.android.tsx
import { Android } from 'one/android'
import { useState } from 'react'

export function NotificationCard() {
  const [enabled, setEnabled] = useState(true)

  return (
    <Android.Card composeStyle={{ padding: 16 }}>
      <Android.Switch
        label="Push alerts"
        isOn={enabled}
        onIsOnChange={setEnabled}
      />
    </Android.Card>
  )
}
```

You can also import app-authored `OneModule` functions and `@Composable` views from TypeScript, or add `.kt` route screens in `routes/`. See [Swift and Kotlin](native-source.md) and [Android Compose](native/android-compose.md).

## Push notifications, passkeys, and App Links

- **Firebase Cloud Messaging (FCM)** requires a source build. Set `native.app.notifications.push: true` and point `native.app.android.googleServicesFile` to your Firebase `google-services.json`. Call `One.Notifications.requestPermissions()` and `One.Notifications.getDevicePushToken()` to register the device token with your backend, and send FCM data payloads containing `title` and `body` for foreground and tap handling.
- **Passkeys and App Links**: Host `.well-known/assetlinks.json` on your domain listing your `applicationId` and the SHA-256 fingerprint of the key that signs installed builds (Google's app signing key for Play installs). Grant `delegate_permission/common.handle_all_urls` for App Links and `delegate_permission/common.get_login_creds` for Android 14+ Credential Manager passkeys.
- **Test a deep link**:

```bash
adb shell am start -W -a android.intent.action.VIEW -d "myapp://settings/profile"
```

## Related

- [Android Compose](native/android-compose.md)
- [Swift and Kotlin](native-source.md)
- [Deep linking](guides-deep-linking.md)
- [Notifications](native/notifications.md)
