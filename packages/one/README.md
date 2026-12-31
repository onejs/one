# One

One is a React framework for websites, web apps and native apps, in a single binary.

## Install

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

## Overview

You write HTML, CSS and React. On the web, One renders ordinary DOM, with static pages, server rendering and API routes. On iOS, macOS, Android and Linux the same pages run as native apps with real system controls and no WebView.

## What you can build

| Project | How One fits |
| --- | --- |
| Website or blog | Static pages with `+ssg`, Markdown files as pages, and any static host. |
| Web app | Server rendering, loaders and API routes, with Tailwind and the React packages you already use. |
| Web app that may become a mobile app later | Start with `native: false`. When you want an app, remove that line and `one check` lists what to change for native. |
| Mobile or desktop app | Native controls, device APIs and over-the-air updates. A web version is optional. |
| Existing React Native app | It runs on One as it is, and you move screens over one at a time. See [Upgrade from One v2](https://onestack.dev/docs/upgrade). |

One works with any backend, database and auth provider. It does not need Tamagui or a sync engine.

## Features

| Capability | Details |
| --- | --- |
| Web rendering per route | Each page is static, server rendered or client rendered, and outputs plain DOM. |
| Compiled to machine code | Native release builds run on Bun's ahead-of-time engine instead of an interpreter and support over-the-air updates. |
| Native and custom rendering | Real UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK controls alongside HTML/CSS rendering, Skia 2D Canvas, and WGSL shaders in the same tree, with no WebView or JS bridge. |
| Complete native APIs | 45+ native controls and 60+ device services including purchases, passkeys, notifications, on-device AI, and widgets, plus Swift or Kotlin routes when needed. |
| Web standards | Semantic HTML and CSS, including Tailwind v4, run on every platform. |
| Single binary | Routing, loaders, desktop windows, OTA updates, tests, and coding-agent tools (`one check`, `one verify`, `one mcp`) in one tool. |

## How it works

Bun is the whole toolchain. It bundles web and native from one source tree without Vite, Metro, or Babel. It is also the native JavaScript engine. In development, code runs on Bun's JavaScriptCore with fast refresh. For release, Bun compiles it ahead of time into machine code. On the web, One renders to the browser DOM. On native, a shared C++ core handles layout and input and displays platform controls. To run an existing React Native or One v2 app, set `native.reactNative: true`.

See [onestack.dev](https://onestack.dev) and [the documentation](https://onestack.dev/docs).
