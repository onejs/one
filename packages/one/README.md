# One

The fastest cross-platform framework: native apps and the web from one binary.

## Install

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

## Overview

One is a cross-platform framework running React on its own engine. Apps compile to machine code, combine platform-native UI with fully controlled custom styling and WGSL/Skia effects across iOS, macOS, Android, and Linux, reach native OS APIs directly, and ship the same code to the web.

| Capability | Details |
| --- | --- |
| Compiled to machine code | Release builds run on Bun's ahead-of-time engine instead of an interpreter and support over-the-air updates. |
| Hybrid native and custom rendering | Real UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK controls alongside HTML/CSS rendering, Skia 2D Canvas, and WGSL shaders in the same tree, with no WebView or JS bridge. |
| Complete native APIs | 45+ native controls and 60+ device services including purchases, passkeys, notifications, on-device AI, and widgets, plus Swift or Kotlin routes when needed. |
| Fast on the web | Renders straight to the DOM with server rendering, static generation, or SPA per route. |
| Web standards | Semantic HTML and CSS, including Tailwind v4, run on every platform. |
| Single binary | Routing, loaders, desktop windows, OTA updates, tests, and coding-agent tools (`one check`, `one verify`, `one mcp`) in one tool. |

## How it works

Bun is the whole toolchain. It bundles web and native from one source tree without Vite, Metro, or Babel. It is also the native JavaScript engine. In development, code runs on Bun's JavaScriptCore with fast refresh. For release, Bun compiles it ahead of time into machine code. On the web, One renders to the browser DOM. On native, a shared C++ core handles layout and input and displays platform controls. To migrate from React Native or One v2, set `native.reactNative: true` and convert screens one at a time. See [Upgrade from One v2](https://onestack.dev/docs/upgrade).

See [onestack.dev](https://onestack.dev) and [the documentation](https://onestack.dev/docs).
