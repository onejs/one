---
title: "Platform Support"
description: "What every One UI control and One.* service does across iOS, macOS, Android, Linux, and web."
---

Every One API type-checks for all five targets, so one shared codebase compiles everywhere. What runs differs by platform: a native implementation, a safe fallback, or nothing at all.

## Reading the tables

- **Yes** means the API runs on that platform's native implementation.
- **Missing** means the platform has no implementation: `One.Foo` is `undefined` there, so calling it throws a `TypeError`. Keep the call behind `process.env.ONE_PLATFORM` or in a platform file (`.ios.tsx`, `.android.tsx`).
- **Throws** means rendering the view or calling the method throws an error.
- **Rejects** means the async call returns a rejected promise, so a `catch` handles it.
- **No-op** / **Empty** means the call succeeds without side effects or returns an empty result.

During server-side rendering there is no device or browser host, so device services report unavailable there.

## Shared `one/ui` controls

| Control | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| [Form controls](../ui-controls.md) | Native core / UIKit | Native core / AppKit | Native core / Material | Native core / GTK | Accessible DOM |
| [Dialog](../ui-dialog.md) & [Sheet](../ui-sheet.md) | UIKit sheets & alerts | AppKit panels | Material 3 dialogs & sheets | GTK dialogs | Top-layer `<dialog>` |
| [Menu](../ui-menu.md) & [Popover](../ui-popover.md) | `UIMenu` & tooltips | `NSMenu` & popovers | `PopupMenu` | GTK menus & popovers | Top-layer `[popover]` |
| [VirtualList and scrolling](../ui-virtual-list.md) | UIKit scroll / table host | AppKit scroll host | Compose scroll host | GTK scroll host | DOM virtualizer |
| [Tabs, Presence, and Glass](../ui-disclosure.md) | Native tabs & `Glass` | Native tabs | Material `TabLayout` & `Glass` | Native core | Accessible DOM & CSS |
| [Code and Diff](../ui-code.md) | 13-scope scanner | 13-scope scanner | 13-scope scanner | 13-scope scanner | 13-scope scanner |
| [Shaders, Canvas, and 3D](../graphics.md) | Skia & Metal | Skia & Metal | Skia & Vulkan | Vulkan shaders; no Canvas | Canvas 2D & WebGPU |
| [Image](image.md) | Yes | Yes | Yes | Yes | `<img>` |
| [Icons](icons.md) | SF Symbols | SF Symbols | Material Icons | SVG / custom | Custom element |
| [Effects](effects.md) | UIKit blur & masks | Core Animation | RenderEffect (API 31+) | CSS / fallback | CSS `backdrop-filter` |
| [Safe area](safe-area.md) | Yes | Yes | Yes | Yes | CSS `env()` insets |
| [Adaptive layout](adaptive-layout.md) | Size classes | Window width | Foldable & size classes | Window width | Responsive viewport |
| [Map](map.md) | MapKit | Missing | Google Maps, with a key | Missing | Renders nothing |
| [Pager](ui-pager.md) | Paging `UIScrollView` | Missing | `ViewPager2` | Missing | CSS scroll snap |
| [Text Input (`UI.TextInput`)](text-input.md) | SwiftUI `TextField` | Missing (use `UI.Input`) | Missing (use `UI.Input`) | Missing (use `UI.Input`) | `<input>` / `<textarea>` |
| [Portal](portal.md) | Yes | Missing | Yes | Yes | Yes |
| [Picture in Picture](picture-in-picture.md) | Yes | Missing | Yes | Missing | Children render inline |
| [Camera preview](camera.md) | Yes | Unsupported | Yes | Unsupported | MediaDevices and BarcodeDetector |

## Platform-specific views

| API | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| [SwiftUI views (`iOS.*`)](ios-stacks.md) | Yes | Missing | Missing | Missing | Throws |
| [Compose views (`Android.*`)](android-compose.md) | Throws | Missing | Yes | Missing | Throws |
| [Desktop windows (`one/desktop`)](../guides-desktop-native.md) | N/A | Multi-window AppKit | N/A | GTK host | N/A |
| [Toolbar](toolbar.md) | Yes | Header items as window toolbar items | No-op | No-op | Header pickers only |
| [Zoom transitions](zoom-transitions.md) | iOS 18+ | No-op | No-op | No-op | Drawn by One |
| [Split view](split-view.md) | iPad / iOS | Native split view | Single column | Single column | Column layout |

## App, lifecycle, and runtime

| API | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| [App State, Keyboard, Focus](app-state.md) | Yes | Yes | Yes | Yes | Yes |
| [Gestures and Animation](gestures-and-animation.md) | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` | `one/values` + `Gestures` |
| [Background work (`'use background'`)](background-computation.md) | Native JS worker | Native JS worker | Native JS worker | Native JS worker | Module Web Worker |
| [Updates (OTA)](updates.md) | Signed whole-app and module updates | Rejects | Signed whole-app updates | Reload refreshes, the rest rejects | Reload refreshes, the rest rejects |
| [Profiler](profiler.md) | Yes (dev & release) | No-op | No-op | No-op | No-op (use Dev Tools) |
| [App Info](app-info.md) | Yes | Yes | Yes | Yes | Version only |
| [Background Tasks](background-tasks.md) | Yes | Rejects | JobScheduler, in a live process | Missing | No-op |
| [App Intents](app-intents.md) | Shortcuts | Rejects | Missing | Missing | No-op |
| [Widgets & Live Activities](ios-widgets.md) | Yes | Rejects | Widgets; activities reject | Missing | Rejects |
| [App Icon](app-icon.md) | Yes | Yes | Yes | Missing | Rejects |
| [Launch Screen](launch-screen.md) | Yes | Yes | Yes | No-op | No-op |
| [Quick Actions](quick-actions.md) | Yes | Rejects | App shortcuts | Missing | No-op |
| [Store Review](store-review.md) | Yes | Rejects | Yes | Missing | No-op |
| [Keep Awake](keep-awake.md) | Yes | Yes | Yes | Missing | Wake Lock |

## Identity, AI, and commerce

| API | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| [LanguageModel](language-model.md) | Foundation Models (iOS 26+) | Foundation Models (macOS 26+) | Gemini Nano (AICore) | Missing | Unsupported |
| [Passkeys](passkeys.md) | `ASAuthorization` | `ASAuthorization` | Credential Manager (API 34+) | Missing | WebAuthn |
| [Local Authentication](local-authentication.md) | Face ID / Touch ID | Touch ID | BiometricPrompt (API 30+) | Missing | Rejects |
| [Purchases](purchases.md) | StoreKit 2 | Rejects | Google Play Billing | Missing | Empty products, the rest rejects |
| [Sign in with Apple](auth.md) | Yes | Rejects | Missing | Missing | Rejects |
| [Device Attestation](device-attestation.md) | App Attest | App Attest | Key attestation, Play Integrity | Missing | Rejects |
| [Crypto](crypto.md) | Native | Native | Web Crypto with MD5 | Missing | Web Crypto |

## Storage, media, sensors, and sharing

| API | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| [Storage](storage.md) | C++ log | C++ log | `SharedPreferences` | `localStorage` | `localStorage` |
| [SecureStore](secure-store.md) | Keychain | Keychain | Encrypted Keystore | Missing | Rejects |
| [ProtectedStore](protected-store.md) | Biometric Keychain | Keychain | Missing | Missing | Rejects |
| [Database (SQLite)](database.md) | Sync & `openAsync` | Sync & `openAsync` | Sync | Missing | Key-value fallback |
| [FileSystem](file-system.md) | Yes | Yes | Yes | Missing | Browser storage |
| [DocumentPicker](document-picker.md) | Yes | Yes | Yes | GTK chooser | File dialog |
| [Clipboard](clipboard.md) | Yes | Yes | Yes | Yes | Clipboard API |
| [ImagePicker](image-picker.md) | Yes | Yes | Yes | Missing | File dialog |
| [ImageManipulator](image-manipulator.md) | Yes | Rejects | Yes | Missing | Canvas |
| [PhotoLibrary](photo-library.md) | Yes | Rejects | Yes, no albums | Missing | Empty |
| [Audio](audio.md) | Yes | Yes | Yes | Yes | Browser APIs |
| [Speech](speech.md), [SpeechSynthesis](speech-synthesis.md) | Yes | Yes | Yes | Missing | Browser APIs |
| [Notifications](notifications.md) | Local & APNs | Local & APNs | Local & FCM | Missing | Browser Notifications |
| [Share](share.md) | Yes | Yes | Yes | Missing | Web Share API |
| [Share Target](share-target.md) | iOS Share Extension | Rejects | Share intents | Missing | Rejects |
| [Location](location.md) & [Geofencing](geofencing.md) | Yes | Rejects | Yes | Missing | Geolocation API |
| [Map Services](map-services.md) | Search, autocomplete, directions | Rejects | Search; directions with a key | Missing | Empty search, the rest rejects |
| [Haptics](haptics.md) | Yes | Yes | Yes | No-op | Browser API / No-op |
| [Motion](motion.md) | Yes | Rejects | Yes | Missing | Browser API |
| [Device](device.md), [Network](network.md), [Battery](battery.md), [Brightness](brightness.md) | Yes | Yes | Yes | Missing | Browser API / No-op |
| [Contacts](contacts.md) | Yes | Rejects | Yes | Missing | Browser / Picker |
| [Calendar](calendar.md), [Print](print.md) | Yes | Yes | Yes; no reminders | Missing | Browser / Picker |
| [Localization](localization.md) | Yes | Yes | Yes | Missing | Browser |
| [Browser](browser.md) | Yes | Yes | Yes | Missing | Browser |
| [Open URL](open-url.md) | Yes | Yes | Yes | `Linking.open` only | Browser |
