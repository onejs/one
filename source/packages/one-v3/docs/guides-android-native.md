---
title: "Android builds"
description: "Build and test an Android APK with the installed CLI, use built-in Compose controls, and configure App Links."
---

Android is in preview. `one build --target android` compiles the same React, HTML and CSS into an Android app that draws with One's shared C++ layout, CSS and rendering core and uses Material 3 and Jetpack Compose controls. There is no Metro, Babel or `react-native-web` step.

## Prerequisites

- Linux on `x86_64`, or Apple Silicon macOS for `--target android`
- On macOS, a running local Docker engine with Linux `amd64` container support and file sharing for the build output and One runtime cache. One runs the Android AoT compiler in an `ubuntu:24.04` container and packages the APK with the macOS SDK.
- A One release with an Android runtime for your target. With a matching local runtime, pass `--runtime /path/to/runtime` to the build.
- The Android SDK at `ANDROID_HOME`, with command-line tools, build-tools 37.0.0, the `android-37.0` platform and NDK `27.1.12297006`
- A JDK with `java`, `javac`, `jar` and `keytool` on your `PATH`
- Android platform-tools and an emulator or a USB-debugging device that `adb devices` lists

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

# an x86_64 emulator, from a Linux x86_64 host
one build --target android-x86_64 --outdir ./build-android-x86
```

The installed CLI uses the prebuilt Android runtime, which includes the built-in Compose controls and selects the drawing host when needed. App-authored Kotlin modules and routes, Firebase push and the on-device language model require building the app and its Android host together from source.

The ARM64 build writes `./build-android/android/app.apk`, signed with a debug key it generates. Install it on a connected ARM64 device with `adb -s <ADB_SERIAL> install -r ./build-android/android/app.apk`. It does not yet make an App Bundle or sign with a release key, so a Play Store upload is not possible yet. Set `ONE_SERVER_URL` to your HTTPS origin when you build so loaders and API calls reach your server.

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

With a source build, you can also import app-authored `OneModule` functions and `@Composable` views from TypeScript, or add `.kt` route screens in `routes/`. See [Swift and Kotlin](native-source.md) and [Android Compose](native/android-compose.md).

## Push notifications, passkeys, and App Links

- **Firebase Cloud Messaging (FCM)** requires a source build. Set `native.app.notifications.push: true` and point `native.app.android.googleServicesFile` to your Firebase `google-services.json`. Call `One.Notifications.requestPermissions()` and `One.Notifications.getDevicePushToken()` to register the device token with your backend, and send FCM data payloads containing `title` and `body` for foreground and tap handling.
- **Passkeys and App Links**: Host `.well-known/assetlinks.json` on your domain listing your `applicationId` and your release signing certificate SHA-256 fingerprint. Grant `delegate_permission/common.handle_all_urls` for App Links and `delegate_permission/common.get_login_creds` for Android 14+ Credential Manager passkeys.
- **Test a deep link**:

```bash
adb shell am start -W -a android.intent.action.VIEW -d "myapp://settings/profile"
```

## Related

- [Android Compose](native/android-compose.md)
- [Swift and Kotlin](native-source.md)
- [Deep linking](guides-deep-linking.md)
- [Notifications](native/notifications.md)
