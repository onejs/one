---
title: "Coming from Expo"
description: "Map Expo and React Native community packages onto One built-in HTML, one/ui controls, and One.* device services."
---

One does not need Expo, Metro or React Native UI packages. Most device features that took separate `expo-*` packages are built into `one` under `One.*`, and layouts and controls move to semantic HTML, CSS and `UI.*`. Not every service runs on every platform; [Platform Support](platform-support.md) lists which do.

## Key shifts from Expo to One

| Area | Shift in One |
| --- | --- |
| UI and styling | Replace `<View>`, `<Text>`, `<Pressable>`, `<FlatList>`, and `StyleSheet` with semantic HTML (`main`, `section`, `button`, `p`, `span`), CSS (`One.CSSProperties`, `style()`, `light-dark()`), and `one/ui` (`VirtualList`, `Dialog`, `Sheet`, `Popover`, `Tabs`, `Presence`). |
| Config and CLI | Replace `app.json`, `metro.config.js`, and `babel.config.js` with `one.config.ts`, and use `one dev`, `one check`, `one test`, `one verify`, and `one build`. |
| Service conventions | Methods drop the `Async` suffix, cheap checks like `isAvailable()` are synchronous, enums become lowercase string unions (`'charging'`, `'wifi'`, `'light'`), and listeners return `{ remove() }` or an unsubscribe function. |
| Environment variables | Prefix client-visible variables with `ONE_PUBLIC_` instead of `EXPO_PUBLIC_`. |

```tsx
import { One } from 'one'

export async function copy(text: string) {
  // was: await Clipboard.setStringAsync(text) from expo-clipboard
  await One.Clipboard.setString(text)
}
```

## Package map

| Expo / community package | One equivalent |
| --- | --- |
| `expo-router` | Built-in file routing, `routes.ts`, `Link`, `Stack`, `Tabs`, `useRouter`, `loader` |
| `expo-application` | [One.AppInfo](app-info.md) |
| `expo-apple-authentication` | [One.Auth.Apple](auth.md) |
| `expo-audio` | [One.Audio](audio.md) |
| `expo-background-task` | [One.BackgroundTasks](background-tasks.md) (and [`'use background'`](background-computation.md) for in-app workers) |
| `expo-battery` | [One.Battery](battery.md) & `useBatteryLevel` / `usePowerState` |
| `expo-blur` | [UI.Blur / UI.ShaderEffect](effects.md) |
| `expo-brightness` | [One.Brightness](brightness.md) |
| `expo-calendar` | [One.Calendar](calendar.md) |
| `expo-camera` | [UI.Camera](camera.md) |
| `expo-clipboard` | [One.Clipboard](clipboard.md) |
| `expo-contacts` | [One.Contacts](contacts.md) |
| `expo-crypto` | [One.Crypto / one/crypto](crypto.md) |
| `expo-device` | [One.Device](device.md) |
| `expo-document-picker` | [One.DocumentPicker](document-picker.md) |
| `expo-file-system` | [One.FileSystem](file-system.md) |
| `expo-font` | [UI.Fonts / useFonts](fonts.md) |
| `expo-haptics` | [One.Haptics](haptics.md) |
| `expo-image` | `<img>` & [UI.Image](image.md) |
| `expo-image-manipulator` | [One.ImageManipulator](image-manipulator.md) |
| `expo-image-picker` | [One.ImagePicker](image-picker.md) |
| `expo-keep-awake` | [One.KeepAwake / useKeepAwake](keep-awake.md) |
| `expo-linear-gradient` | CSS `linear-gradient()` & [Gradients](gradients.md) |
| `expo-local-authentication` | [One.LocalAuthentication](local-authentication.md) |
| `expo-location` | [One.Location](location.md) & [Geofencing](geofencing.md) |
| `expo-mail-composer`, `expo-sms` | [MessageUI](message-ui.md) |
| `expo-media-library` | [One.PhotoLibrary](photo-library.md) |
| `expo-network` | [One.Network / useNetworkState](network.md) |
| `expo-notifications` | [One.Notifications](notifications.md) |
| `expo-print` | [One.Print](print.md) |
| `expo-screen-capture` | [One.ScreenCapture / usePreventScreenCapture](screen-capture.md) |
| `expo-screen-orientation` | [One.ScreenOrientation](screen-orientation.md) |
| `expo-secure-store` | [One.SecureStore](secure-store.md) |
| `expo-sensors` | [One.Motion](motion.md), [Barometer](barometer.md), [LightSensor](light-sensor.md), [Pedometer](pedometer.md) |
| `expo-sharing` | [One.Share](share.md) |
| `expo-speech` | [One.SpeechSynthesis](speech-synthesis.md) |
| `expo-splash-screen` | [One.LaunchScreen](launch-screen.md) |
| `expo-sqlite` | [one/database](database.md) |
| `expo-store-review` | [One.StoreReview](store-review.md) |
| `expo-symbols` | [UI.Icon](icons.md) |
| `expo-tracking-transparency` | [One.AppTracking](app-tracking.md) |
| `expo-updates` | [One.Updates](updates.md) |
| `expo-web-browser` | [One.Browser](browser.md) |
| `react-native-maps` | [UI.Map](map.md) |
| `react-native-pager-view` | [UI.Pager](ui-pager.md) |
| `react-native-safe-area-context` | [UI.SafeArea / useSafeAreaInsets](safe-area.md) |
| `react-native-reanimated` | [`one/values` + `motion`](../styling.md#reactive-values) & [`UI.Presence`](../app-model.md#exit-transitions) |
| `react-native-gesture-handler` | [`useGesture`](../styling.md#gestures) |
| `@shopify/flash-list` / `FlatList` | [`UI.VirtualList`](../app-model.md#virtualized-lists) |

## Common API renames

### Clipboard, Haptics, and SecureStore

| Expo | One |
| --- | --- |
| `Clipboard.getStringAsync()` | `One.Clipboard.getString()` |
| `Clipboard.setStringAsync(text)` | `One.Clipboard.setString(text)` |
| `Haptics.selectionAsync()` | `One.Haptics.selection()` |
| `Haptics.impactAsync(ImpactFeedbackStyle.Light)` | `One.Haptics.impact('light')` |
| `Haptics.notificationAsync(NotificationFeedbackType.Success)` | `One.Haptics.notification('success')` |
| `SecureStore.getItemAsync(k)` / `setItemAsync(k, v)` | `One.SecureStore.getItem(k)` / `setItem(k, v)` |

### ImagePicker, DocumentPicker, and Share

| Expo | One |
| --- | --- |
| `ImagePicker.launchImageLibraryAsync()` | `One.ImagePicker.launchLibrary()` |
| `ImagePicker.launchCameraAsync()` | `One.ImagePicker.launchCamera()` |
| `DocumentPicker.getDocumentAsync()` | `One.DocumentPicker.getDocument()` |
| `Sharing.shareAsync(uri)` | `One.Share.share([{ type: 'file', value: uri }])` |

### Location and Geofencing

| Expo | One |
| --- | --- |
| `Location.getForegroundPermissionsAsync()` | `One.Location.getPermissionStatus()` |
| `Location.requestForegroundPermissionsAsync()` | `One.Location.requestWhenInUsePermission()` |
| `Location.getCurrentPositionAsync()` | `One.Location.getCurrentPosition()` |
| `Location.watchPositionAsync(opts, fn)` | `One.Location.watchPosition(fn, onError, opts)` |
| `Location.startGeofencingAsync(task, regions)` | `One.Location.startMonitoring(region)` |

### Launch screen and OTA updates

- Call `One.LaunchScreen.preventAutoHide()` at module startup and `One.LaunchScreen.hide()` when your first screen is ready.
- Configure `native.app.updates` in `one.config.ts` and call `One.Updates.fetch()` / `One.Updates.reload()` instead of `expo-updates`.
