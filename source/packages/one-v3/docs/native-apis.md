---
title: "Native platform APIs"
description: "Complete directory of One.* device services, OS permissions, SQLite, purchases, passkeys, profiler, and lifecycle contracts."
---

Device and OS services are namespaces on `One`; their hooks are named imports from `one`.

One has no data sync or user account service. Bring your own sync engine and auth provider, use route loaders or `+api.ts` routes for server HTTP, and `one/database` for SQLite on the device.

## Core services

| API | Capabilities |
| --- | --- |
| [One.Purchases](native/purchases.md) | StoreKit 2 (iOS/macOS) and Google Play Billing (Android): products, purchases, entitlements, transaction listeners, sync |
| [One.Passkeys](native/passkeys.md) | WebAuthn / ASAuthorization / Android Credential Manager passkey registration and sign-in |
| [One.LocalAuthentication](native/local-authentication.md) | Face ID, Touch ID, and Android strong biometric prompts |
| [One.Notifications](native/notifications.md) | Permissions, local scheduling, push tokens (APNs / FCM), response listeners |
| [One.Storage](native/storage.md) | Synchronous key-value storage |
| [One.SecureStore](native/secure-store.md) | Keychain and encrypted Android storage, async and sync |
| [One.ProtectedStore](native/protected-store.md) | Keychain items behind biometrics or the device passcode |
| [one/database](native/database.md) | SQLite (`new Database(path)`, async worker `Database.openAsync(path)`, `openKeyValue`) |
| [One.Clipboard](native/clipboard.md) | Read, write and check clipboard text |
| [One.Haptics](native/haptics.md) | Selection, impact, and notification feedback |
| [One.Network, useNetworkState](native/network.md) | Read and subscribe to network connectivity state |
| [One.Browser](native/browser.md) | System in-app browser and authentication sessions |
| [One.Auth.Apple](native/auth.md) | Sign in with Apple on iOS |
| [One.Linking.open, One.openShare, One.openSettings](native/open-url.md) | Open a URL, the system share sheet, or your app's settings |
| [One.Share](native/share.md) & [One.ShareTarget](native/share-target.md) | Outbound system share sheet and inbound iOS Share Extension drafts |
| [One.Crypto, one/crypto](native/crypto.md) | SHA digests, AES-GCM encryption (with `AESEncryptionKey` and `AESSealedData` from `one`), secure random bytes |
| [One.Updates](native/updates.md) | Check, download, stage, and apply signed OTA JS + asset updates with automatic rollback |
| [One.Profiler](native/profiler.md) | Zero-cost-when-off JSC sampling, native phase breakdown, UIKit HUD, and render highlights |

## Media, sensors, and system services

| API | Capabilities |
| --- | --- |
| [One.ImagePicker](native/image-picker.md) | Library picker and system camera capture |
| [One.DocumentPicker](native/document-picker.md) | System file picker with metadata and cancellation |
| [One.PhotoLibrary](native/photo-library.md) | Query, save, export, and manage Photos assets and albums |
| [One.ImageManipulator](native/image-manipulator.md) | Crop, resize, rotate, and encode local images |
| [UI.Camera](native/camera.md) | Live camera preview and barcode/QR scanning |
| [One.Audio](native/audio.md) | Audio playback, recording, background sessions, Now Playing (`useAudioPlayer`, `useAudioPlayerStatus`) |
| [One.Speech](native/speech.md) | On-device and system speech recognition |
| [One.SpeechSynthesis](native/speech-synthesis.md) | System text-to-speech voices and utterance queue |
| [One.LanguageModel](native/language-model.md) | Apple Foundation Models (iOS/macOS 26+) and Android Gemini Nano (AICore) |
| [One.FileSystem](native/file-system.md) | Sandbox file and directory operations |
| [One.Location](native/location.md) | Current location, continuous watch, geocoding, and [Geofencing](native/geofencing.md) |
| [One.MapServices](native/map-services.md) | Place search, autocomplete suggestions, and turn-by-turn directions |
| [One.Contacts](native/contacts.md) | Contact search, CRUD, and system contact picker |
| [One.Calendar](native/calendar.md) | Events, reminders, and recurrence rules |
| [One.Device](native/device.md) & [One.Localization](native/localization.md) | Hardware info, locales (`useLocales`), calendars (`useCalendars`) |
| [One.AppInfo](native/app-info.md) & [One.AppState](native/app-state.md) | Bundle ID, version, build number, `bundleURL`, lifecycle, linking, keyboard, and focus |
| [One.Battery](native/battery.md), [One.Brightness](native/brightness.md), [One.Motion](native/motion.md), [One.Barometer](native/barometer.md), [One.LightSensor](native/light-sensor.md), [One.Pedometer](native/pedometer.md) | Device power and sensor streams |
| [One.ScreenOrientation](native/screen-orientation.md) & [One.ScreenCapture](native/screen-capture.md) | Orientation locking, screenshot events, and capture prevention (`usePreventScreenCapture`) |
| [One.BackgroundTasks](native/background-tasks.md) | OS-scheduled background execution (for in-process off-thread JS work, use [`'use background'`](native/background-computation.md)) |
| [One.DeviceAttestation](native/device-attestation.md), [One.AppTracking](native/app-tracking.md), [One.AppIcon](native/app-icon.md), [One.LaunchScreen](native/launch-screen.md), [One.KeepAwake](native/keep-awake.md), [One.Print](native/print.md), [One.StoreReview](native/store-review.md), [One.QuickActions](native/quick-actions.md), [One.AppIntents](native/app-intents.md) | System integrations |
| [one/widgets, one/widgets, WidgetUI](native/ios-widgets.md) | WidgetKit extensions and ActivityKit Live Activities |

## Example: secure storage and connectivity

```ts fileName=lib/session.ts
import { One } from 'one'

export async function saveToken(token: string) {
  await One.SecureStore.setItem('session', token)
}

export async function readToken() {
  return One.SecureStore.getItem('session')
}
```

```tsx fileName=components/ConnectionBadge.tsx
import { useNetworkState } from 'one'

export function ConnectionBadge() {
  const network = useNetworkState()
  return <span>{network.isConnected ? 'Online' : 'Offline'}</span>
}
```

Set the usage descriptions and entitlements a permission needs under `native.app` in `one.config.ts` (see [Native setup](native-setup.md)) before calling its API, and rebuild the app after changing them.
