---
title: "One Native"
description: "Build native iOS, macOS, Android, and Linux screens and use OS services directly from the one package."
---

Native apps are part of `one`. On a native target, One renders your HTML and CSS through its own C++ layout, style, input and rendering core, next to real UIKit, AppKit, Compose and GTK controls, your own SwiftUI and Compose views, and OS services built on Nitro.

Start with [Native setup](native-setup.md), then read [App model and One UI](app-model.md), [Native components](native-components.md), [Native platform APIs](native-apis.md) and the [Native reference](/native).

## Namespaces

```tsx
import { One, useNativeState, useSizeClass, useWindowSize } from 'one'
```

| Namespace | Purpose |
| --- | --- |
| `one/ui` | Controls that work on every platform: inputs, overlays (`Dialog`, `Sheet`, `Popover`, `Menu`, `Toast`), `Tabs`, `VirtualList`, `Presence`, `Canvas`, `Drawing`, `Shader`, `ShaderEffect`, `SafeArea`. |
| `One` | OS and device services (`Haptics`, `Purchases`, `Notifications`, `Passkeys`, `LocalAuthentication`, `ImagePicker`, `DocumentPicker`, `Speech`, `LanguageModel`, `Storage`, `SecureStore`, `Database`, `Clipboard`, `Share`, `Location`, `Network`, `Updates`, `Crypto`, `Profiler`). |
| `one/ios` | SwiftUI and UIKit views (`Form`, `Section`, `Toggle`, `List`, `Chart`, `GlassEffect`, …) and other iOS-only APIs. |
| `one/macos` | AppKit controls; windows and menus are declared with `one/desktop`. |
| `one/android` | Jetpack Compose and Material 3 views, Android colors and native menus. |

## Platform branching

Use `one/ui` controls when every platform should behave the same. For a platform's own widgets, branch on `process.env.ONE_PLATFORM`, which the build replaces so the other branches drop out, or put each version in a `.ios.tsx`, `.android.tsx`, `.macos.tsx`, `.linux.tsx`, `.desktop.tsx` or `.web.tsx` file.

```tsx fileName=components/NotificationsToggle.tsx
import * as UI from 'one/ui'
import { iOS } from 'one/ios'
import { useState } from 'react'

export function NotificationsToggle() {
  const [enabled, setEnabled] = useState(true)

  if (process.env.ONE_PLATFORM === 'ios') {
    return (
      <iOS.Toggle
        label="Notifications"
        isOn={enabled}
        onIsOnChange={setEnabled}
      />
    )
  }

  return (
    <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
      <UI.Switch.Root checked={enabled} onCheckedChange={setEnabled}>
        <UI.Switch.Thumb />
      </UI.Switch.Root>
      <span>Notifications</span>
    </label>
  )
}
```

## Native routes and modules

A route file in `routes/` can be `.swift` (SwiftUI) or `.kt` (Compose), and TypeScript can import typed functions and views from Swift and Kotlin files. See [Swift and Kotlin](native-source.md) and [Native screens](native-screens.md). Community [Nitro packages](native-source.md#nitro-packages) from npm compile into the app when you import them.
