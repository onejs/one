---
title: "One Native"
description: "How One organizes portable HTML, one/ui controls, One.* OS services, and platform-specific views across iOS, macOS, Android, Linux, and web."
---

One compiles one React, HTML, and CSS codebase to the real DOM on web and to a shared C++ layout, CSS, input, and rendering core backed by real platform controls on iOS, macOS, Android, and Linux. All native controls and OS services ship inside `one` with zero extra runtime dependencies.

## Namespace organization

Reach for semantic HTML and `UI.*` first so your screens stay portable across every host. Use `one/ios`, `one/macos`, or `one/android` when a screen needs a platform-specific control directly.

| Namespace | What it provides |
| --- | --- |
| HTML + CSS | Semantic elements (`main`, `section`, `button`, `input`, `a`, `ul`, `li`) with camelCase styles, CSS custom properties, `light-dark()`, and compiled `style()`. |
| `UI.*` | Portable controls and overlays (`Dialog`, `Sheet`, `AlertDialog`, `Popover`, `Menu`, `ContextMenu`, `Select`, `Tabs`, `Tooltip`, `Toast`, `VirtualList`, `Code`, `Diff`, `Markdown`, `Presence`, `Button`, `Input`, `Slider`, `Switch`, `Canvas`, `Drawing`, `Shader`, `ShaderEffect`). |
| `One.*` | OS device services (`Haptics`, `Purchases`, `Notifications`, `Passkeys`, `LocalAuthentication`, `ImagePicker`, `DocumentPicker`, `Speech`, `SpeechSynthesis`, `LanguageModel`, `Storage`, `SecureStore`, `Clipboard`, `Share`, `Location`, `Network`, `Audio`, `Database`, `Updates`, `Crypto`, `Profiler`). |
| `iOS.*` | SwiftUI and UIKit views (`Form`, `Toggle`, `List`, `Chart`, `GlassEffect`, `NavigationSplitView`) and iOS-specific APIs. |
| `macOS.*` | AppKit controls, window chrome, and desktop integration (`one/desktop`). |
| `Android.*` | Jetpack Compose and Material 3 views, Material colors, and Android menus. |

Hooks such as `useWindowSize`, `useSizeClass`, `useNativeState`, `useFonts`, `useNetworkState`, and `useReducedMotion` are named imports from `one`.

## Choosing platform code cleanly

Check `process.env.ONE_PLATFORM` for small compile-time branches (dead-code eliminated per target), or split larger platform views into `.ios.tsx`, `.android.tsx`, `.macos.tsx`, `.linux.tsx`, `.desktop.tsx`, and `.web.tsx` files imported without the suffix.

```tsx fileName=components/CopyCode.tsx
import { One } from 'one'
import * as UI from 'one/ui'

export function CopyCode({ code }: { code: string }) {
  async function copy() {
    await One.Clipboard.setString(code)
    One.Haptics.notification('success')
  }

  return (
    <UI.Button onClick={() => void copy()}>
      Copy {code}
    </UI.Button>
  )
}
```

Some `One.*` services exist on every host and need no branching: `One.Clipboard` writes everywhere, and `One.Haptics` gives native feedback on mobile and does nothing on web. Others are missing on some hosts, where calling them throws a `TypeError`; [Platform Support](platform-support.md) lists which. Security-sensitive APIs such as `One.LocalAuthentication` reject where they are present but unsupported.

## Platform behavior summary

| Layer | Web | iOS / macOS | Android / Linux |
| --- | --- | --- | --- |
| HTML + CSS | Browser DOM | Native C++ core | Native C++ core |
| `UI.*` | Accessible DOM | UIKit / AppKit native controls | Material 3 / GTK native controls |
| `iOS.*` | Throws unless guarded | SwiftUI / UIKit on iOS; missing on macOS | Missing |
| `Android.*` | Throws unless guarded | Throws on iOS; missing on macOS | Compose on Android; missing on Linux |
| `One.*` services | Browser API, no-op, or rejects | Native OS frameworks | Native OS frameworks where present; see [Platform Support](platform-support.md) |

## App configuration

Configure the app name, scheme and icon in the `app` block, and app identifiers, permissions, push notifications, passkey associated domains, and OTA update versions under `native.app` in `one.config.ts`. Manifest and native code changes require rebuilding the native binary (`one build --target ...`), while JavaScript and CSS edits hot-reload during `one dev`.

For local-first data and sync, plug in any sync engine (see [Data and sync](../data.md#plugging-in-a-sync-engine)). For on-device SQLite storage, use `one/database` and `Database.openAsync`.
