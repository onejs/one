---
title: "Native capabilities"
description: "What each platform supports, desktop windows, keyboard commands, passkeys, notifications, camera, speech, purchases, background work and native builds."
---

Start with portable HTML, CSS, and `UI.*` components, and reach for a platform file when you need an OS capability. Import platform variants without their suffix (`Foo.web.tsx`, `Foo.native.tsx`, `Foo.ios.tsx`, `Foo.android.tsx`, `Foo.desktop.tsx`, `Foo.macos.tsx`, `Foo.linux.tsx`); the most specific file wins. Use `One.platform` for a runtime label or `process.env.ONE_PLATFORM` for a branch the bundler eliminates at build time.

`One.*` holds the device services (`One.Haptics`, `One.Storage`, `One.Notifications` and the rest). Controls and the larger subsystems import from their own subpaths:

```ts
import * as UI from 'one/ui'
import { Values, useValue } from 'one/values'
import { Gestures, useGesture } from 'one/gestures'
import { iOS } from 'one/ios'
import { Android } from 'one/android'
import { macOS } from 'one/macos'
import { Windows } from 'one/desktop'
import { Database } from 'one/database'
import { LiveActivities, Widgets, WidgetUI } from 'one/widgets'
```

## Platform support matrix

| Capability | Web | iOS | macOS | Android | Linux |
| --- | --- | --- | --- | --- | --- |
| Portable HTML + CSS + `style()` | Browser DOM | Native C++ core | Native C++ core | Native C++ core | Native C++ core |
| `UI.*` overlays (`Dialog`, `Sheet`, `Popover`, `Menu`) | Accessible DOM | UIKit form sheets & menus | AppKit panels & menus | Material 3 dialogs & sheets | GTK dialogs & popovers |
| `UI.VirtualList` | DOM virtualizer | Native UIKit scroll host | Native AppKit scroll host | Native Compose scroll host | Native GTK scroll host |
| `UI.Canvas` + `UI.Drawing` | Canvas 2D | Skia | Skia | Skia | Unavailable |
| `UI.Shader` (WGSL) | WebGPU + fallback | Metal | Metal | Vulkan + fallback | Vulkan + fallback |
| `UI.ShaderEffect` (`sample_backdrop`) | Canvas ref + fallback | Native layer backdrop | Native layer backdrop | Fallback | Fallback |
| `One.Keyboard` / `UI.Focus` / `_commands.ts` | DOM keyboard & shortcuts | Hardware keyboard + UIKeyCommand | AppKit menus + shortcuts | Hardware keyboard | GTK shortcuts |
| `One.Desktop` (`_desktop.ts`) | Not applicable | Not applicable | Multi-window, menus, docked snap | Not applicable | Desktop host |
| `'use background'` workers | Module Web Worker | Native JS worker | Native JS worker | Native JS worker | Native JS worker |
| `One.Purchases` | Empty product list | StoreKit 2 | Rejects | Missing | Missing |
| `One.Passkeys` | WebAuthn | ASAuthorization | ASAuthorization | Credential Manager (API 34+) | Unavailable |
| `One.LocalAuthentication` | Unavailable | Face ID / Touch ID | Touch ID | BiometricPrompt (API 30+) | Unavailable |
| `One.LanguageModel` | Unavailable | Foundation Models (iOS 26+) | Foundation Models (macOS 26+) | Gemini Nano via AICore | Unavailable |
| `one/database` (SQLite) | Key-value stores only | Sync + `openAsync` worker | Sync + `openAsync` worker | Key-value stores only | Missing |
| `One.Updates` (OTA) | Not applicable | Signed JS + asset updates | Disabled | Signed JS + asset updates | Not applicable |
| Native routes (`.swift` / `.kt`) | TypeScript routes | SwiftUI `.swift` routes | SwiftUI `.swift` routes | Compose `.kt` routes | TypeScript routes |

For a view that runs only on iOS or Android, place the code in the matching platform file. On iOS, keep `one/ios/*` SDK imports out of shared modules so the build links only the frameworks your app uses. Configure OS permissions and entitlements under `native.app` in `one.config.ts`.

`UI.Glass` takes div props, `style`, `variant` (`regular` or `clear`), `interactive`, `tint`, `fallback` and `skin` on every platform. iOS 26 and later draw SwiftUI glass in that variant. macOS draws an `NSGlassEffectView`, which ignores `variant` and `tint`. Everywhere else it is clear, with `tint` as its color, and `fallback` takes an element to draw behind the children, such as `<UI.Blur />`. Its corners follow the style's `borderRadius`. For SwiftUI's own glass options on iOS, use `iOS.GlassEffect`. For a glass button on macOS, use `macOS.Button` with `bezelStyle="glass"`; `borderShape` takes AppKit's `automatic`, `capsule`, `roundedRectangle` or `circle`.

## iOS SDK bindings

Use a `.ios.tsx` file to import generated Apple frameworks from `one/ios/*`. Configure a `UIView` or `UIViewController` there, then pass its handle to `iOS.UIKitView`. UIKit manages its contents and interaction.

```tsx CalendarView.ios.tsx
import { iOS } from 'one/ios'
import { UICalendarView } from 'one/ios/UIKit'

export function createCalendarView() {
  return UICalendarView.init()
}

export function CalendarView({ view }: { view: UICalendarView }) {
  return <iOS.UIKitView view={view} style={{ height: 420 }} />
}
```

Where `style` sets no width or height, One measures the view. Each open dimension takes the view's intrinsic content size. Without one, it fills the space the parent offers, or takes the size its Auto Layout constraints fit where that space is unbounded, as along a row. When the view's size changes, increase `measureRevision` to measure it again.

## macOS SDK bindings

Use a `.macos.tsx` file to import generated Apple frameworks. AppKit calls that require the main actor return promises. Configure the native view during setup, then pass its handle to `macOS.AppKitView`. AppKit manages its contents and interaction.

Generated members keep Swift's base names. When several Swift declarations share a base name, the generated name appends the argument labels, so `init(frame:configuration:)` becomes `WKWebView.initFrameConfiguration(frame, configuration)`. Search the generated declarations in `.one/types/packages/one/native/apple/sdk/<platform>-types/<Framework>.d.ts`, whose comments show the Swift declarations, for the Swift name you know. Check `one/ui`, `one/macos` and `one/ios` for a ready-made component before building a view from SDK calls.

```tsx GlassView.macos.tsx
import { macOS } from 'one/macos'
import { NSGlassEffectView } from 'one/macos/AppKit'

export async function createGlassView() {
  const view = await NSGlassEffectView.init()
  await view.setCornerRadius(20)
  await view.setEffectIsInteractive(true)
  return view
}

export function GlassView({ view }: { view: NSGlassEffectView }) {
  return <macOS.AppKitView view={view} style={{ width: 160, height: 56 }} />
}
```

`setEffectIsInteractive` requires macOS 27. To mount a generated SwiftUI view, create an `NSHostingView` with `NSHostingView.initRootView` from `one/macos/SwiftUI` and pass its handle to the same component.

Where `style` sets no width or height, the view takes its intrinsic content size, or its `fittingSize` when it has none in either dimension. When that size changes, increase `measureRevision` to measure it again.

## Android Material Theme

Wrap a root or subtree in `Android.MaterialTheme` to supply a brand Material 3 color scheme for `one/android` Compose controls.

```tsx examples/material-theme.tsx
import { Android } from 'one/android'
import type { ReactNode } from 'react'

export function MaterialTheme({ children }: { children: ReactNode }) {
  return (
    <Android.MaterialTheme
      colorScheme={{
        light: { primary: '#0f766e', onPrimary: '#ffffff' },
        dark: { primary: '#2dd4bf', onPrimary: '#042f2e' },
      }}
    >
      {children}
    </Android.MaterialTheme>
  )
}
```

`colorScheme` accepts optional `light` and `dark` maps of the 48 Material 3 `ColorScheme` roles (`ComposeMaterialColors`). Any omitted role falls back to Compose's `lightColorScheme()` or `darkColorScheme()` defaults (with `surfaceTint` following `primary` when omitted), and omitting the active appearance keeps the device's dynamic color scheme. Changing `colorScheme` at runtime recomposes wrapped controls dynamically, and a nested `Android.MaterialTheme` overrides the scheme for its subtree. Off Android, it renders its children unchanged.

## Native build settings

Native builds compile the app's stylesheets; set `native.css: false` to skip them. Apps run on the standalone host, which resolves packages with the `one-native` export condition and skips React Native package mappings. Apps that depend on React Native set `native.reactNative: true` for the compatibility host.

## One UI overlays

Import `{ Dialog }` from `one/ui`. With `presentation="adaptive"`, `Dialog.Root` renders a card at 600px or wider and a bottom sheet below that. On iOS the card is a UIKit form sheet and the sheet fits its content. Android uses Material dialog windows and bottom sheets with up to three detents.

`UI.Popover.Root` accepts controlled `open` and `onOpenChange` props. On web, iOS, and Android, `anchor` accepts an element or a virtual element whose `getBoundingClientRect()` returns viewport coordinates. Menu and ContextMenu use native platform menus (PopupMenu on Android, UIMenu on iOS), and Tabs maps to native tab bars where applicable.

On touch devices, `UI.Tooltip` supplies a VoiceOver or TalkBack hint. Pointer hover shows the system tooltip on iPad, macOS, Android, and web.

## Keyboard, focus, commands, and desktop windows

Use HTML focus behavior and `UI.*` controls first. `UI.Focus` supplies focus scopes and focus groups across web and native. `useKeyboardValues()` from `one` returns the on-screen keyboard's height and progress as values, and `One.Keyboard` dismisses or refocuses it and reports its show and hide events. For hardware shortcuts, declare commands in `routes/_commands.ts` with `defineCommands` and bind handlers in React with `useCommand`. `Mod` maps to Command on Apple keyboards and Control elsewhere.

```ts fileName=routes/_commands.ts
import { defineCommands } from 'one'

export default defineCommands({
  'notes.new': { label: 'New note', shortcut: 'Mod+Shift+N' },
})
```

On macOS, `routes/_desktop.ts` declares windows and menus. Declare a `main` window and give each window a route and a size. Set `titleBar: 'unifiedCompact'` for the unified toolbar at AppKit's compact height, `titleBar: 'none'` for a borderless window and `background: 'transparent'` for a window shaped by its painted content. `snap` sets the docking distance in points.

`one/desktop` exports `defineDesktop`, `openWindow`, `quitApp`, `useAppEvent`, `useDesktopCapabilities`, `useWindow` and `useWindows`. When both windows declare `snap`, opening an owned window with `openWindow(kind, params, { owner, presentation: 'window' })` docks it below its owner when space permits. Dragging its title bar detaches it, dragging the main window carries docked windows together, and closing the owner closes its owned windows.

## Cryptography

`Crypto` from `one/crypto` (also `One.Crypto`) hashes with `digest` and `digestString` and encrypts with AES-GCM through `aesEncrypt` and `aesDecrypt`; `one` exports the `AESEncryptionKey` and `AESSealedData` classes. The web uses Web Crypto and iOS and macOS use CommonCrypto. Android and Linux have no `One.Crypto`. For random bytes, use the runtime's `crypto.getRandomValues`. See [Crypto](native/crypto.md).

```ts fileName=lib/fingerprint.ts
import { Crypto } from 'one/crypto'

export function fingerprint(text: string) {
  return Crypto.digestString('SHA-256', text)
}
```

## Local authentication

Use `One.LocalAuthentication`. `canEvaluatePolicy()` reports whether enrolled biometrics are available. `evaluatePolicy(reason)` resolves to `true` on match and `false` on cancellation; other OS failures reject.

```ts fileName=lib/local-authentication.ts
import { One } from 'one'

export async function confirmExport() {
  const { available } = One.LocalAuthentication.canEvaluatePolicy()
  return available && One.LocalAuthentication.evaluatePolicy('Confirm the export')
}
```

On iOS, set `native.app.ios.faceIdUsageDescription` in `one.config.ts`. macOS uses enrolled Touch ID. Android 11+ uses strong biometrics (reporting `biometryType: 'unknown'` when the modality is unspecified). Web reports unavailable; use passkeys for server-backed sign-in.

## Passkeys

Use `One.Passkeys`, with the `PasskeyRequestOptions` type from `one`. Call `isAvailable()`, then `create()` to register a passkey or `get()` to sign a server challenge. Dismissed prompts resolve to `null`. Verify the returned credential response, challenge, and relying party on your server.

```ts fileName=lib/passkeys.ts
import { One, type PasskeyRequestOptions } from 'one'

export async function signIn(request: PasskeyRequestOptions) {
  if (await One.Passkeys.isAvailable()) return One.Passkeys.get(request)
  return null
}
```

Pass challenges, user IDs, and credential IDs as base64url strings. The relying party ID is the bare domain name without scheme or port.

| Platform | Setup |
| --- | --- |
| Web | Uses WebAuthn in a secure context. |
| iOS | Add `webcredentials:example.com` to `native.app.ios.associatedDomains` in `one.config.ts`, sign with Associated Domains, and list your app under `webcredentials.apps` in `.well-known/apple-app-site-association`. |
| macOS | Include the matching associated domains entitlement in your build entitlements file. |
| Android 14+ | Add `native.app.android.applicationId` and your signing certificate fingerprint to `.well-known/assetlinks.json` with `delegate_permission/common.get_login_creds`. |

## Notifications

Use `One.Notifications` from `one`. Enable local notifications with `native.app.notifications` in `one.config.ts`. On iOS, set `push: true` for APNs (`apsEnvironment` defaults to `'development'`; set `'production'` for TestFlight and App Store builds). On Android, set `native.app.notifications.push: true` and point `native.app.android.googleServicesFile` to your Firebase config file.

```ts fileName=lib/notifications.ts
import { One } from 'one'

export async function showExportReady() {
  const permission = await One.Notifications.requestPermissions()
  if (!permission.granted) return
  return One.Notifications.schedule({
    content: { title: 'Export ready' },
    trigger: null,
  })
}
```

`isPushAvailable()` checks whether the native binary was built with push enabled. `getDevicePushToken()` registers with APNs or FCM and returns the token for your server. On web, call `requestPermissions()` from a user interaction in a secure context.

## Camera, photos, and files

Use `One.ImagePicker` and `One.DocumentPicker`. Call `One.ImagePicker.launchLibrary()` for media and `One.DocumentPicker.getDocument()` for files, or `One.DocumentPicker.getDirectory()` for a folder on macOS. Canceled pickers resolve to `{ canceled: true, assets: null }`. Successful native picks return cached file URLs.

Set `native.app.imagePicker.camera` to the camera usage description before calling `requestCameraPermissions()` and `launchCamera()`.

```ts fileName=lib/camera.ts
import { One } from 'one'

export async function capturePhoto() {
  const permission = await One.ImagePicker.requestCameraPermissions()
  if (!permission.granted) return
  const photo = await One.ImagePicker.launchCamera()
  if (!photo.canceled) return photo.assets[0]
}
```

## Speech

Use `One.Speech` for speech recognition and `One.SpeechSynthesis` for text-to-speech. Set `native.app.speech.microphone` and `native.app.speech.recognition` in `one.config.ts`. Check `One.Speech.isAvailable()` and call `requestPermissions()`, then `start(options, onEvent)` returns a session: call its `stop()` for a final transcript or `abort()` to end it with no further events.

Use `One.SpeechSynthesis.getAvailableVoices()` to list voices and `One.SpeechSynthesis.speak()` to queue utterances with progress callbacks.

## iOS Share Extension

Set `native.app.ios.shareExtension` in `one.config.ts` to accept items from the iOS share sheet. Share an App Group between the host app and the extension.

```ts fileName=examples/share-extension/one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'ReadingList' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.readinglist',
        shareExtension: {
          appGroup: 'group.com.example.readinglist',
          displayName: 'Reading List',
          principalClass: 'ReadingListShareController',
          sources: ['native/ReadingListShareController.swift'],
          accepts: { text: true, webURLs: 1 },
        },
      },
    },
  },
} satisfies OneProjectOptions
```

Subclass `OneShareTargetViewController` in Swift, override `configuration` with the App Group and accepted UTIs, and override `makeAdapter()` with your `OneShareTargetAdapter`. The build places the extension at `PlugIns/OneShareExtension.appex` under `<bundleId>.share`.

## On-device language model

Use `One.LanguageModel`. Call `getAvailability()` before calling `generate()`.

```ts fileName=lib/summarize.ts
import { One } from 'one'

export async function summarize(text: string) {
  const status = await One.LanguageModel.getAvailability()
  if (!status.available) return
  return One.LanguageModel.generate(text, { instructions: 'Summarize in one sentence.' })
}
```

On iOS 26+ and macOS 26+ this calls Apple Foundation Models. On standalone Android builds, set `native.app.android.languageModel: true` to enable Gemini Nano via AICore. Builds without a local runtime report `unsupported`.

## Purchases

`One.Purchases` sells in-app products through StoreKit 2 on iOS with `getProducts`, `purchase`, `getCurrentEntitlements`, `getUnfinishedTransactions`, `finishTransaction`, `addTransactionListener` and `sync`. On the web `getProducts` resolves an empty list and the other calls reject; on macOS every call rejects; Android and Linux have no `One.Purchases`. See [Purchases](native/purchases.md).

```ts fileName=lib/purchases.ts
import { One } from 'one'

export async function buyPro() {
  const products = await One.Purchases.getProducts(['pro_monthly'])
  if (!products.length) return null
  const result = await One.Purchases.purchase(products[0]!.id)
  if (result.status === 'purchased' && result.transaction) {
    await One.Purchases.finishTransaction(result.transaction.id)
  }
  return result
}
```

## Background work

Move heavy CPU work off the main thread by placing `'use background'` at the top of a top-level `export async function` declaration. One extracts the function and its worker-only imports into a dedicated background worker on both web and native, keeping the UI thread responsive.

```ts fileName=lib/searchIndex.ts
export async function rankMatches(items: { id: string; text: string }[], query: string) {
  'use background'
  const needle = query.trim().toLowerCase()
  return items.filter((item) => item.text.toLowerCase().includes(needle))
}
```

Parameters and return values must be serializable (`structuredClone`), and the body may reference only local variables, parameters, worker globals (`fetch`, `crypto`, `URL`, `TextEncoder`, etc.), and static imports from worker-safe modules. See [Background Computation](native/background-computation.md) for the full compiler rules and concurrency patterns with `startTransition`.

## Errors

One's own APIs throw a `One.Error`, which has a typed `code` and, when the system gave an original error, a `cause`. Failures an app usually handles have a class of their own on the API that throws them, so check them with `instanceof`.

```ts fileName=lib/restore.ts
import { One } from 'one'

export async function restore() {
  try {
    const { status } = await One.Purchases.sync()
    return status
  } catch (error) {
    if (error instanceof One.Purchases.ConnectionError) return 'offline'
    if (error instanceof One.Error) console.error(error.code, error.message)
    throw error
  }
}
```

| API | Classes |
| --- | --- |
| `One.Audio` | `PermissionError`, `BusyError` |
| `One.Browser` | `BlockedError` |
| `One.Contacts`, `One.PhotoLibrary` | `PermissionError`, `NotFoundError` |
| `One.FileSystem` | `NotFoundError`, `ExistsError`, `PermissionError` |
| `One.ImagePicker`, `One.Motion`, `One.Notifications` | `PermissionError` |
| `One.LocalAuthentication` | `LockoutError`, `NotEnrolledError`, `PasscodeNotSetError` |
| `One.Location` | `PermissionError`, `UnavailableError` |
| `One.ProtectedStore` | `CancelledError`, `AuthenticationError`, `NotFoundError`, `ExistsError` |
| `One.Purchases` | `ConnectionError` |

Closing a picker, a sign in or a purchase sheet is an answer, not a failure. Those calls resolve and say so in what they return, such as `status: 'cancelled'`.

## Uncaught errors

On iOS and Android, an error a handler, timer or promise leaves uncaught reaches `globalThis` as it does in a browser. Errors arrive as an `error` event, an `ErrorEvent` whose `error` holds what was thrown. Unhandled rejections arrive as an `unhandledrejection` event, a `PromiseRejectionEvent` with `promise` and `reason`. So `globalThis.addEventListener('error', …)` reports crashes from every platform, and crash reporters that listen for these events work unchanged. Calling `preventDefault()` keeps the error out of the device log.

```ts
globalThis.addEventListener('error', (event) => {
  if (event instanceof ErrorEvent) report(event.error)
})
globalThis.addEventListener('unhandledrejection', (event) => {
  report((event as PromiseRejectionEvent).reason)
})
```

## Over-the-air updates

Publish signed updates for iOS and Android release builds from your static host or CDN. One matches the runtime version and application ID, verifies the signed manifest, and downloads the update for the installed binary. On iOS, pass the binary’s module contract to keep unchanged modules compiled. Native changes require a new binary and runtime version. See the [Over-the-air updates guide](guides-ota-updates.md) and the [Updates API reference](native/updates.md).

## Build targets

| Target | Build path |
| --- | --- |
| Web | `one dev`, `one build`, `one serve`, and `one export`. |
| iOS device and simulator | On an Apple Silicon Mac with Xcode, run `one build --target ios` or `--target ios-simulator`. Device builds also require signing. |
| macOS | On an Apple Silicon Mac, run `one build --target macos`. |
| Android | On Linux x86_64, Windows through WSL 2 or an Apple Silicon Mac, `one dev --target android` runs the app on a phone or emulator, and `one build --target android` writes an ARM64 APK (`--target android-x86_64` for an x86_64 emulator). See [Android apps](guides-android-native.md). |
| Linux x86_64 | Run `one build --target linux` to use the pinned compiler and GTK runtime. It writes the app bundle beside the prebuilt GTK host and a `run` launcher. The app runs in a Wayland session with the viewporter protocol and a Vulkan driver, and needs GTK 4 (4.12 or newer), libadwaita (1.4 or newer), WebKitGTK 6.0, VTE for GTK 4, libsecret, Fontconfig and GStreamer. Flatpak builds use the matching GNOME SDK. |
| Windows x64 | Run `one dev --target windows` to open a WinUI window that reloads on edits. `one build --target windows` writes the app beside the prebuilt host in a self-contained folder. Use [one test](testing.md) to drive the executable. |

An iOS build links a privacy framework only for a service the app uses. When it links one whose usage description the app did not set, the build adds a short description naming what the permission allows. Set the matching `native.app` field to write your own. App Store archives, Mac App Store builds and signed Android releases need `app.icon`, since an app without one shows the One icon. The archive step stops before signing when the app has no icon, lacks a usage description, or embeds a framework or extension whose `Info.plist` App Store Connect would reject.
