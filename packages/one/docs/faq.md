---
title: "FAQ"
description: "Common questions about One's Bun compiler, native core, styling model, data layer, and upgrading."
---

### What is One good for?

Websites, web apps, and native apps that share code with either. It suits a web project that may need a mobile app later, because the same pages can run natively. If you need streaming React Server Components, use another framework: One renders server components in loaders, without an RSC router.

### Can I use One for web-only projects?

Yes. Set `native: false` in `one.config.ts`. You keep file routes, SSG, SSR and SPA modes, loaders, API routes, `one/markdown`, `style()`, `one check`, `one test`, `one verify`, and deployment to Bun, Node, Cloudflare Workers, Vercel or a static host. Tailwind and React packages made for the browser, such as Radix, work as usual.

### Can I add a native app later?

Yes. Remove `native: false` and run `one check`. It lists the HTML, CSS and browser APIs that have no native equivalent. Packages that need the browser DOM stay on the web in `.web.tsx` files.

### Do I need Tamagui or Zero?

No. One has its own styling and controls, and works with any backend, database or sync engine.

### Why does One build with Bun and its own C++ core?

One Bun toolchain builds web and native, so there is no Vite and Metro config split, no Babel transforms and no `react-native-web` layer. On native, Bun's JavaScriptCore also replaces Hermes: release builds compile your JavaScript to machine code ahead of time instead of interpreting bytecode, which is where most of the startup and rendering speed comes from. The shared C++ core does layout, CSS, input, and hit-testing, then shows the result with real UIKit, AppKit, Compose, and GTK controls. The framework package bundles its own dependencies, React included. See [Benchmarks](benchmarks.md).

### Do I write React Native `<View>` and `<Text>` in One?

No. Write semantic HTML (`main`, `section`, `header`, `button`, `input`, `a`, `p`, `ul`, `li`) styled with camelCase CSS or `style()` classes. On the web, One renders real DOM. On iOS, macOS, Android and Linux, One's native engine renders the portable HTML and CSS subset beside `UI.*` native controls. `one check` and the TypeScript preset keep shared code inside that subset.

### Does One have a built-in database or sync API?

No. One has no data-sync or user-auth API. Bring your own sync engine and auth provider, use `loader` exports and `+api.ts` endpoints for server HTTP, and `one/database` for SQLite on the device. See [Data and sync](data.md).

### What is the difference between `UI.*` and `One.*`?

- `UI.*` holds controls, adaptive native overlays (`Dialog`, `Sheet`, `Popover`, `Menu`, `ContextMenu`, `AlertDialog`, `Tabs`, `Select`, `Toast`, `Tooltip`), `VirtualList`, `Presence`, 2D Canvas (`Canvas`, `Drawing`), and WGSL shaders (`Shader`, `ShaderEffect`).
- `One.*` holds OS and device services (`Haptics`, `Purchases`, `Notifications`, `Passkeys`, `LocalAuthentication`, `ImagePicker`, `DocumentPicker`, `Speech`, `LanguageModel`, `Storage`, `SecureStore`, `Clipboard`, `Share`, `Location`, `Network`, `Updates`, `Crypto`, `Profiler`).

### Does One support React Server Components (RSC)?

Not as a streaming RSC router. A route `loader` can return server-rendered JSX (as `renderMarkdownFile` and `renderMarkdownBlock` in `one/markdown` do), with `'use client'` islands for interactive parts. Components rendered in a loader run only on the server and ship no JavaScript.

### Can I mix SwiftUI or Jetpack Compose screens into a One app?

Yes. Put `.swift` (SwiftUI) or `.kt` (Compose) route files in the routes folder beside `.tsx` routes. One generates typed route and parameter bindings for them from the same manifest. A root `_layout.swift` lets SwiftUI own the navigation stack.

### How does background work run off the main thread?

Put `'use background'` as the first statement of a top-level `export async function`. One moves the function and its imports into a background worker, on web and native.

### How do I upgrade an older One app?

See [Upgrade](upgrade.md).

### How do coding agents work with One?

`one create` writes an `AGENTS.md`, and `one` keeps its docs in `.one/docs/`. Agents use `one mcp` to search the docs, `one check` for portability and TypeScript errors, and `one verify` to build, test and audit accessibility, overflow and scrolling.
