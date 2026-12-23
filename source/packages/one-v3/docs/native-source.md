---
title: "Swift and Kotlin"
description: "Import Swift and Kotlin source files from TypeScript as typed async functions, SwiftUI views and Jetpack Compose components."
---

A TypeScript file can import a Swift (`.swift`) or Kotlin (`.kt`) source file. One reads its declarations, writes a declaration file beside it (`Device.d.swift.ts`, `Device.d.kt.ts`), and compiles the bindings into the app: Swift into iOS and macOS apps, Kotlin into Android apps. There is no bridge code to write.

```tsx
import { Device } from './native/Showcase/Device.swift'

const hash = await Device.sha256('hello')
```

A route file can also be `.swift` or `.kt`. See [Native screens](native-screens.md) and [Routing, loaders, and deployment](routing.md#native-routes).

## Swift functions

Swift sources live in a Swift package: a directory with a `Package.swift`. The directory name is the package's name, so keep it unique and different from your app's name. The package cannot depend on other packages (`.package(...)`).

```swift fileName=native/Showcase/Package.swift
// swift-tools-version: 6.2
import PackageDescription

let package = Package(
  name: "Showcase",
  platforms: [.iOS(.v17)],
  targets: [
    .executableTarget(name: "Showcase", path: ".", swiftSettings: [.swiftLanguageMode(.v6)]),
  ]
)
```

A type conforming to `PeachModule` becomes a named export. It needs an initializer that takes no arguments, and each of its methods that is not `private` or `fileprivate` becomes a typed async function:

```swift fileName=native/Showcase/Device.swift
import CryptoKit
import UIKit

@MainActor final class Device: PeachModule {
  init() {}

  func info() -> [String: String] {
    ["model": UIDevice.current.model, "system": UIDevice.current.systemVersion]
  }

  func sha256(_ text: String) -> String {
    SHA256.hash(data: Data(text.utf8)).map { String(format: "%02x", $0) }.joined()
  }
}
```

```ts
import { Device } from './native/Showcase/Device.swift'

await Device.info()
await Device.sha256('hello')
```

A method may be `async` and `throws`; a thrown error rejects the promise. A method whose only parameter is a callback is a subscription instead: see [Native events](native-source-events.md).

## SwiftUI views

A `public struct` conforming to `View` becomes a named React component. Its stored properties without a value are props, and closures are callbacks, which must return `Void`:

```swift fileName=native/Showcase/Level.swift
import SwiftUI

public struct Level: View {
  let value: Double
  let onChange: (Double) -> Void

  public var body: some View {
    Slider(value: Binding(get: { value }, set: onChange))
  }
}
```

```tsx
import { Level } from './native/Showcase/Level.swift'

<Level value={value} onChange={setValue} />
```

A view is built with its memberwise initializer, so a custom `init` is an error. A property with a value stays inside the view: a `let` constant, or a property wrapper such as `@State` with its initial value. A wrapper without a value, such as `@Binding`, is an error. An optional prop is `T?`, and a `var` may only default to `nil`.

On iOS, a package's `@main` type is its default export, a component that takes untyped props. macOS rejects a package with a `@main` view.

## Kotlin functions and Compose views

The installed CLI and a source build both compile app-authored Kotlin. A source build with React Native finds Kotlin files anywhere in the app outside `android/`, `ios/`, `node_modules/`, `dist/`, `build/` and `types/`. In One's own Android host, an app lists the Kotlin files it imports under `native.androidModules.sources` in `one.config.ts`, along with any Maven coordinates or local `.aar` and `.jar` files under `native.androidModules.dependencies`; `.kt` route screens need no listing.

A package can ship Kotlin modules for the apps that use it. List them in the package's `package.json`, with paths relative to the package. An app builds them like its own `native.androidModules` once its code imports the package, so installing a package for its JavaScript alone links none of its native code:

```json fileName=package.json
{
  "name": "@vendor/one-qr",
  "one": {
    "androidModules": {
      "sources": ["android/Qr.kt"],
      "dependencies": ["com.google.zxing:core:3.5.3"]
    }
  }
}
```

An `object` implementing `OneModule` becomes a named export whose methods are async functions; a `suspend` function is awaited. A `@Composable` function that is not `private` or `internal`, has a capitalized name and returns `Unit` becomes a React component. Its `Modifier` parameter must default to `Modifier`, and other parameters may only default to `null`:

```kotlin fileName=native/Device.kt
import android.os.Build
import androidx.compose.material3.Slider
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import dev.onejs.one.source.OneModule
import java.security.MessageDigest

object Device : OneModule {
    fun info(): Map<String, String> =
        mapOf("model" to Build.MODEL, "system" to Build.VERSION.RELEASE)

    fun sha256(text: String): String =
        MessageDigest.getInstance("SHA-256")
            .digest(text.toByteArray())
            .joinToString("") { "%02x".format(it) }
}

@Composable
fun Level(value: Double, onChange: (Double) -> Unit, modifier: Modifier = Modifier) {
    Slider(value = value.toFloat(), onValueChange = { onChange(it.toDouble()) }, modifier = modifier)
}
```

In One's own Android host, `OneAppContext.applicationContext` is the app's `Context`, and `OneAppContext.currentActivity` is the host `FragmentActivity` while it lives, for SDKs that open their own screens, such as billing, sign-in and review flows. Its `lifecycle`, `activityResultRegistry` and `addOnNewIntentListener` cover resume, pause, activity results and new intents:

```kotlin fileName=native/Wifi.kt
import android.content.Intent
import android.provider.Settings
import dev.onejs.one.app.OneAppContext
import dev.onejs.one.source.OneModule

object Wifi : OneModule {
    fun openSettings() {
        val activity = OneAppContext.currentActivity ?: error("One's activity has closed")
        activity.startActivity(Intent(Settings.ACTION_WIFI_SETTINGS))
    }
}
```

## Boundary types

| Swift | Kotlin | TypeScript |
| --- | --- | --- |
| `String` | `String` | `string` |
| `Bool` | `Boolean` | `boolean` |
| `Double`, `Float`, `Int` | `Double`, `Float`, `Int`, `Long` | `number` |
| `[T]` | `List<T>` | `T[]` |
| `[String: T]` | `Map<String, T>` | `Record<string, T>` |
| `T?` | `T?` | `T \| null` |
| `Void` | `Unit` | `void` |
| `Date` | `Date` (`java.util.Date`) | `Date` |
| `Data` | `ByteArray` | `Uint8Array` |
| `Codable` struct, enum | `data class`, `enum class` | object type, string or number |

Structs, enums, `Date` and `Data` are described in [Native payload types](native-source-payloads.md). A Swift `Int` result beyond JavaScript's safe integer range rejects rather than lose precision.

Overloads, generics, static methods and default arguments are errors that name the file and line. The defaults allowed are the view and struct ones above and on the payload page.

## One import on every platform

Re-export each platform's native code from platform files, so shared screens import one name:

```text
features/device.ios.tsx      export { Device } from '../native/Showcase/Device.swift'
                             export { Level } from '../native/Showcase/Level.swift'
features/device.android.tsx  export { Device, Level } from '../native/Device.kt'
features/device.tsx          export const Device = { ... } // web
```

## Nitro packages

Community packages built on [Nitro](https://nitro.margelo.com) install from npm and need no config. When the app imports a package with a `nitro.json`, `one build` compiles its native hybrid objects from the package's published source and links them into the app:

```sh
bun add react-native-mmkv@4.3.2 react-native-nitro-modules@0.37.1
```

```tsx
import { createMMKV } from 'react-native-mmkv'

const storage = createMMKV()
storage.set('launches', (storage.getNumber('launches') ?? 0) + 1)
```

The package's JavaScript compiles into your app with your own code and runs in the same JavaScript runtime. There is no bridge and no separate JavaScript thread. Its `react-native` imports resolve to One's platform and native-module compatibility APIs, including `Platform` and `AppState`. A package that uses additional React Native APIs needs support for them in the compatibility layer. Your app code still uses One's APIs.

Calls into a hybrid object run synchronously into the package's C++, Swift or Kotlin. A method that returns a promise does its work on Nitro's threads and resolves back on the JavaScript thread.

- iOS compiles C++ and Swift hybrid objects. CocoaPods dependencies named in the package's podspec at an exact version compile from their published source.
- macOS compiles C++ hybrid objects. A package with Swift hybrid objects fails the macOS build.
- Android builds each package's own `android` project with Gradle, so its C++, Kotlin and Maven dependencies build as they do in a React Native app. It uses the Gradle and Android Gradle plugin versions React Native 0.88 builds with, and downloads Gradle 9.4.1 into `~/.one` the first time. It needs a JDK 17 or newer. The Gradle step adds a few minutes to each Android build, and the packages bring about 12 MB of native libraries, most of it the React Native core library they link against.
- One links Nitro 0.37.1. Install that version of `react-native-nitro-modules`; an Android build with any other version fails and names the version to install. A package generated by nitrogen older than 0.35 or newer than the linked Nitro fails the build and names the version it needs.
- Packages that provide Nitro hybrid objects are supported. Nitro views (`getHostComponent`) are not yet.

### Reaching JavaScriptCore

On iOS and macOS a C++ hybrid object can call JavaScriptCore's C API on the context its JavaScript runs in. Include `<one/IJavaScriptCore.hpp>` and cast the `jsi::Runtime` a raw hybrid method (`registerRawHybridMethod`) receives:

```cpp
#include <one/IJavaScriptCore.hpp>

jsi::Value HybridBridge::attach(jsi::Runtime& runtime, const jsi::Value&, const jsi::Value*, size_t) {
  auto* jsc = jsi::castInterface<margelo::nitro::one::IJavaScriptCore>(&runtime);
  if (!jsc) throw std::runtime_error("attach needs One's JavaScriptCore runtime");
  JSGlobalContextRef context = jsc->globalContext();
  onNativeEvent([jsc, context](const Event& event) {
    deliver(context, event); // calls into JavaScript
    jsc->runTasks();
  });
  return jsi::Value::undefined();
}
```

- `globalContext()` is One's own context. Do not release it. The interface and the context stay valid until that `jsi::Runtime` is destroyed. A reload creates a new runtime on a new context, and the package's JavaScript runs again against it.
- Call both on the main thread, where One runs JavaScript.
- When native code calls into JavaScript with no JavaScript below it, as a delegate, a block or a target-action does, call `runTasks()` after the call returns. The promise reactions, timers and React updates it queued then run at once; otherwise they wait until something else wakes One. Do not call it from inside a JavaScript call, a hybrid method included.
- `castInterface` returns null on any other runtime.

## Rebuilding

With `one dev --target ios-simulator` or `one dev --target ios`, editing an imported Swift file rebuilds and reinstalls the development app automatically. For other targets, rebuild the app after adding or editing Swift or Kotlin files.

Each generated call carries a hash of its native contract. When reloaded JavaScript no longer matches the binary, the call rejects with `E_NATIVE_SOURCE_REBUILD`.
