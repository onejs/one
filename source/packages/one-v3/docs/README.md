---
title: "Introduction"
description: "One is a React framework for websites, web apps and native apps, in a single binary."
---

## Overview

You write HTML, CSS and React. On the web, One renders ordinary DOM, with static pages, server rendering and API routes. On iOS, macOS, Android and Linux the same pages run as native apps with real system controls and no WebView.

## What you can build

| Project | How One fits |
| --- | --- |
| Website or blog | Static pages with `+ssg`, Markdown files as pages, and any static host. |
| Web app | Server rendering, loaders and API routes, with Tailwind and the React packages you already use. |
| Web app that may become a mobile app later | Start with `native: false`. When you want an app, remove that line and `one check` lists what to change for native. |
| Mobile or desktop app | Native controls, device APIs and over-the-air updates. A web version is optional. |
| Existing React Native app | It runs on One as it is, and you move screens over one at a time. See [Upgrade from One v2](upgrade.md). |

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

## Four layers

Every app uses the same layers. Start with HTML and CSS, then use controls, platform components and device services as needed.

<Layers>
  <Layer title="HTML and CSS">
  Semantic elements like `main`, `section`, `button`, and `input`, styled with camelCase inline styles or `style()` classes.
  </Layer>
  <Layer title="Controls (one/ui)">
  Controls and graphics: virtualized lists, sheets, menus, dialogs, tabs, sliders, Canvas drawing, and WGSL shaders.
  </Layer>
  <Layer title="Platform components (one/ios, one/macos, one/android)">
  SwiftUI, AppKit and Compose controls, native toolbars and split views for apps that should look like the platform. See [Native components](native-components.md).
  </Layer>
  <Layer title="Device services (One)">
  Device services such as haptics, notifications, passkeys, purchases, secure storage, speech, location, and updates.
  </Layer>
</Layers>

Use route loaders or `+api.ts` endpoints with any backend, `one/data` for SQLite schemas and migrations, or plug in any sync engine. See [Data and sync](data.md).

<Notice>
  Run `one mcp` to give a coding agent the docs, `one check`, and `one verify`.
</Notice>

## Topics

<TopicGroup title="Getting started">
  <Topic href="/docs/quick-start" title="Quick start">
  Install One, create an app, and run it on the web, in the iPhone simulator, and as a Mac app.
  </Topic>
  <Topic href="/docs/upgrade" title="Upgrade from One v2">
  Move config, routes, and React Native components over.
  </Topic>
  <Topic href="/docs/benchmarks" title="Benchmarks">
  Measured performance and build comparisons.
  </Topic>
</TopicGroup>

<TopicGroup title="Core model">
  <Topic href="/docs/runtime" title="How the runtime works">
  How Bun, the browser DOM, and the shared C++ core fit together, and what runs on each frame.
  </Topic>
  <Topic href="/docs/app-model" title="App model and One UI">
  HTML elements, One UI controls, lists, overlays, and platform files.
  </Topic>
  <Topic href="/docs/css-the-good-parts" title="CSS: The Good Parts">
  How stylesheets compile at build time, what works natively, and what is left out.
  </Topic>
  <Topic href="/docs/styling-reference" title="Styling reference">
  Every property, keyword and selector native supports, and what differs by platform.
  </Topic>
  <Topic href="/docs/styling" title="Styling, values, and gestures">
  Portable CSS, `style()`, `light-dark()`, reactive values, and gestures.
  </Topic>
  <Topic href="/docs/routing" title="Routing, loaders, and deployment">
  File routes, rendering modes, loaders, API routes, and deploy targets.
  </Topic>
  <Topic href="/docs/data" title="Data and sync">
  Bring your own backend, `one/data` schemas, and any sync engine.
  </Topic>
  <Topic href="/docs/typescript" title="TypeScript and one check">
  The strict app preset, JSX types, and portable diagnostics.
  </Topic>
  <Topic href="/docs/markdown" title="Markdown with components">
  Server-rendered Markdown files and streamed component blocks.
  </Topic>
</TopicGroup>

<TopicGroup title="Graphics and native">
  <Topic href="/docs/graphics" title="Shaders, Canvas, and 3D">
  Shaders, shader effects, 2D drawing, and 3D models.
  </Topic>
  <Topic href="/docs/stage-and-skins" title="Stage and skins">
  Canvas-hosted Stage apps, worker embedding, and skins.
  </Topic>
  <Topic href="/docs/native" title="Native capabilities">
  Dialogs, sheets, menus, purchases, commands, desktop windows, device APIs, `'use background'` workers, and native builds.
  </Topic>
</TopicGroup>

<TopicGroup title="Testing, profiling, and agents">
  <Topic href="/docs/testing" title="Testing, verification, and MCP">
  Deterministic tests, full build audits, and the MCP server.
  </Topic>
  <Topic href="/docs/dev-tools" title="Dev tools, profiling, and concurrency">
  Web Dev Tools, native iOS render highlights, One.Profiler, and worker concurrency.
  </Topic>
</TopicGroup>
