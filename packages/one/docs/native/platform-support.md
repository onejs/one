---
title: "Platform Support"
description: "See which One controls and device services run on iOS, macOS, Android, Linux, Windows, and web."
---

Shared TypeScript declarations describe all six platforms. The implementation depends on the target. For example, Linux has `One.DocumentPicker.getDocument()` but lacks `One.FileSystem`. Windows lacks both shared services. For a Windows file picker, use [`FileOpenPicker`](../guides-desktop-native.md#windows-controls-and-sdk-imports).

Run `one check --target windows` or `one check --target linux` to find calls to missing services, unavailable UI controls and imports from another platform's SDK. The check can spot an absent service. A service that exists may still reject an operation, as the tables below show.

Use a platform file for static imports. In shared code, check for the service before you call it.

```ts
import { One } from 'one'

export async function chooseFile() {
  if (!One.DocumentPicker) return
  const result = await One.DocumentPicker.getDocument()
  if (!result.canceled) return result.assets[0]?.uri
}
```

## Reading the tables

- **Yes** means the API runs on that platform's native implementation.
- **Missing** means the platform has no implementation. For example, `One.FileSystem` is `undefined` on Windows, so calling a method on it throws a `TypeError`.
- **Throws** means rendering the view or calling the method throws an error.
- **Rejects** means the async call returns a rejected promise, so a `catch` handles it.
- **No-op** / **Empty** means the call succeeds without side effects or returns an empty result.

During server-side rendering there is no device or browser host, so device services report unavailable there.

## Shared `one/ui` controls

| Control | iOS | macOS | Android | Linux | Windows x64 | Web |
| --- | --- | --- | --- | --- | --- | --- |
| [Form controls](../ui-controls.md) | Native core / UIKit | Native core / AppKit | Native core / Material | Native core / GTK | Shared controls and WinUI text fields | Accessible DOM |
| [Dialog](../ui-dialog.md) & [Sheet](../ui-sheet.md) | UIKit sheets & alerts | AppKit panels | Material 3 dialogs & sheets | GTK dialogs | Shared overlays | Top-layer `<dialog>` |
| [Menu](../ui-menu.md) & [Popover](../ui-popover.md) | `UIMenu` & tooltips | `NSMenu` & popovers | `PopupMenu` | GTK menus & popovers | Shared controls and WinUI menus | Top-layer `[popover]` |
| [VirtualList and scrolling](../ui-virtual-list.md) | UIKit scroll / table host | AppKit scroll host | Compose scroll host | GTK scroll host | Shared list and scroll host | DOM virtualizer |
| [Tabs, Presence, and Glass](../ui-disclosure.md) | Native tabs & `Glass` | Native tabs | Material `TabLayout` & `Glass` | Native core | Shared controls | Accessible DOM & CSS |
| [Code and Diff](../ui-code.md) | 13-scope scanner | 13-scope scanner | 13-scope scanner | 13-scope scanner | 13-scope scanner | 13-scope scanner |
| [Shaders, Canvas, and 3D](../graphics.md) | Skia & Metal | Skia & Metal | Skia & Vulkan | Vulkan shaders; no Canvas | D3D12 rendering | Canvas 2D & WebGPU |
| [Image](image.md) | Yes | Yes | Yes | Yes | Yes | `<img>` |
| [Icons (`UI.Icon`)](icons.md) | SF Symbols | Missing | Use `Android.Icon` | Missing | Missing | Custom element |
| [Effects](effects.md) | UIKit blur & masks | Core Animation | RenderEffect (API 31+) | CSS / fallback | CSS blur | CSS `backdrop-filter` |
| [Safe area](safe-area.md) | Yes | Yes | Yes | Yes | Yes | CSS `env()` insets |
| [Adaptive layout](adaptive-layout.md) | Size classes | Window width | Foldable & size classes | Window width | Window width | Responsive viewport |
| [Map](map.md) | MapKit | Missing | Google Maps, with a key | Missing | Missing | Renders nothing |
| [Pager](ui-pager.md) | Paging `UIScrollView` | Missing | `ViewPager2` | Missing | Missing | CSS scroll snap |
| [Text Input (`UI.TextInput`)](text-input.md) | SwiftUI `TextField` | Missing (use `UI.Input`) | Missing (use `UI.Input`) | Missing (use `UI.Input`) | Missing (use `UI.Input`) | `<input>` / `<textarea>` |
| [Portal](portal.md) | Yes | Missing | Yes | Yes | Yes | Yes |
| [Picture in Picture](picture-in-picture.md) | Yes | Missing | Yes | Missing | Missing | Children render inline |
| [Camera preview](camera.md) | Yes | Unsupported | Yes | Unsupported | Unsupported | MediaDevices and BarcodeDetector |

## Platform-specific views

| API | iOS | macOS | Android | Linux | Windows x64 | Web |
| --- | --- | --- | --- | --- | --- | --- |
| [SwiftUI views (`iOS.*`)](ios-stacks.md) | Yes | Missing | Missing | Missing | Missing | Throws |
| [Compose views (`Android.*`)](android-compose.md) | Throws | Missing | Yes | Missing | Missing | Throws |
| [Desktop windows (`one/desktop`)](../guides-desktop-native.md) | N/A | Multi-window AppKit | N/A | GTK host | WinUI app window | N/A |
| [Toolbar](toolbar.md) | Yes | Header items as window toolbar items | Header buttons and menus | Header buttons, pickers and GTK menus | Header buttons and pickers | [Headless](../guides-headless-web.md#header-items) |
| [Zoom transitions](zoom-transitions.md) | iOS 18+ | No-op | No-op | No-op | No-op | Drawn by One |
| [Split view](split-view.md) | iPad / iOS | Native split view | Single column | Single column | Single column | Column layout |

## App, lifecycle, and runtime

| API | iOS | macOS | Android | Linux | Windows x64 | Web |
| --- | --- | --- | --- | --- | --- | --- |
| [App State, Keyboard, Focus](app-state.md) | Yes | Yes | Yes | Yes | Yes | Yes |
| [Gestures and Animation](gestures-and-animation.md) | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` |
| [Background work (`'use background'`)](background-computation.md) | Native JS worker | Native JS worker | Native JS worker | Main thread | Main thread | Module Web Worker |
| [Updates (OTA)](updates.md) | Signed whole-app and module updates | Rejects | Signed whole-app updates | Reload refreshes, the rest rejects | Reload only | Reload refreshes, the rest rejects |
| [Profiler](profiler.md) | Yes (dev & release) | No-op | No-op | No-op | No-op | No-op (use Dev Tools) |
| [App Info](app-info.md) | Yes | Yes | Yes | Yes | Name, version and bundle URL | Version only |
| [Background Tasks](background-tasks.md) | Yes | Rejects | JobScheduler, in a live process | Missing | Missing | No-op |
| [App Intents](app-intents.md) | Shortcuts | Rejects | Missing | Missing | Missing | No-op |
| [Widgets & Live Activities](ios-widgets.md) | Yes | Rejects | Widgets only | Missing | Missing | Widget writes do nothing, activity starts reject |
| [App Icon](app-icon.md) | Yes | Yes | Yes | Missing | Missing | Rejects |
| [Launch Screen](launch-screen.md) | Yes | Yes | Yes | No-op | No-op | No-op |
| [Quick Actions](quick-actions.md) | Yes | Rejects | App shortcuts | Missing | Missing | No-op |
| [Store Review](store-review.md) | Yes | Rejects | Yes | Missing | Missing | No-op |
| [Keep Awake](keep-awake.md) | Yes | Yes | Yes | Missing | Missing | Wake Lock |

## Identity, AI, and commerce

| API | iOS | macOS | Android | Linux | Windows x64 | Web |
| --- | --- | --- | --- | --- | --- | --- |
| [LanguageModel](language-model.md) | Foundation Models (iOS 26+) | Foundation Models (macOS 26+) | Gemini Nano (AICore) | Missing | Missing | Unsupported |
| [Passkeys](passkeys.md) | `ASAuthorization` | `ASAuthorization` | Credential Manager (API 34+) | Missing | Missing | WebAuthn |
| [Local Authentication](local-authentication.md) | Face ID / Touch ID | Touch ID | BiometricPrompt (API 30+) | Missing | Missing | Rejects |
| [Purchases](purchases.md) | StoreKit 2 | Rejects | Google Play Billing | Missing | Missing | Empty products, the rest rejects |
| [Sign in with Apple](auth.md) | Yes | Rejects | Missing | Missing | Missing | Rejects |
| [Device Attestation](device-attestation.md) | App Attest | App Attest | Key attestation, Play Integrity | Missing | Missing | Rejects |
| [Crypto](crypto.md) | Native | Native | Web Crypto with MD5 | Missing | Missing | Web Crypto |

## Storage, media, sensors, and sharing

| API | iOS | macOS | Android | Linux | Windows x64 | Web |
| --- | --- | --- | --- | --- | --- | --- |
| [Storage](storage.md) | C++ log | C++ log | `SharedPreferences` | `localStorage` | `localStorage` | `localStorage` |
| [SecureStore](secure-store.md) | Keychain | Keychain | Encrypted Keystore | Missing | Missing | Rejects |
| [ProtectedStore](protected-store.md) | Biometric Keychain | Keychain | Keystore | Missing | Missing | Rejects |
| [Database (SQLite)](database.md) | Sync & `openAsync` | Sync & `openAsync` | Sync | Missing | Missing | Key-value fallback |
| [FileSystem](file-system.md) | Yes | Yes | Yes | Missing | Missing | Browser storage |
| [DocumentPicker](document-picker.md) | Yes | Yes | Yes | GTK file chooser | Missing | File dialog |
| [Clipboard](clipboard.md) | Yes | Yes | Yes | Text | Text | Clipboard API |
| [ImagePicker](image-picker.md) | Yes | Yes | Yes | Missing | Missing | File dialog |
| [ImageManipulator](image-manipulator.md) | Yes | Rejects | Yes | Missing | Missing | Canvas |
| [PhotoLibrary](photo-library.md) | Yes | Rejects | Yes, no albums | Missing | Missing | Empty |
| [Audio](audio.md) | Yes | Yes | Yes | Yes | Missing | Browser APIs |
| [Speech](speech.md), [SpeechSynthesis](speech-synthesis.md) | Yes | Yes | Yes | Missing | Missing | Browser APIs |
| [Notifications](notifications.md) | Local & APNs | Local & APNs | Local & FCM | Immediate local only | Missing | Browser Notifications |
| [Share](share.md) | Yes | Yes | Yes | Missing | Missing | Web Share API |
| [Share Target](share-target.md) | iOS Share Extension | Rejects | Share intents | Missing | Missing | Rejects |
| [Location](location.md) & [Geofencing](geofencing.md) | Yes | Rejects | Yes | Missing | Missing | Geolocation API |
| [Map Services](map-services.md) | Search, autocomplete, directions | Rejects | Search; directions with a key | Missing | Missing | Empty search, the rest rejects |
| [Haptics](haptics.md) | Yes | Yes | Yes | No-op | No-op | Browser API / No-op |
| [Motion](motion.md) | Yes | Rejects | Yes | Missing | Missing | Browser API |
| [ScreenOrientation](screen-orientation.md) | Yes | Reads as unknown | Yes | Missing | Missing | Browser API |
| [Device](device.md), [Network](network.md), [Battery](battery.md), [Brightness](brightness.md) | Yes | Yes | Yes | Missing | Missing | Browser API / No-op |
| [Contacts](contacts.md) | Yes | Rejects | Yes | Missing | Missing | Browser / Picker |
| [Calendar](calendar.md), [Print](print.md) | Yes | Yes | Yes; no reminders | Missing | Missing | Browser / Picker |
| [Localization](localization.md) | Yes | Yes | Yes | Missing | Missing | Browser |
| [Browser](browser.md) | Yes | Yes | Yes | Missing | Missing | Browser |
| [Open URL](open-url.md) | Yes | Yes | Yes | `Linking.open` only | `Linking.open` only | Browser |
