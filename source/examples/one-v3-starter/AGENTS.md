# One app

This app is built with One: React, HTML and CSS in one set of files that runs on the web and as a native app on iOS, macOS, Android and Linux.

## Read the docs in this project

One's documentation is in `.one/docs/`. Start with `.one/docs/README.md`. `one mcp` gives a coding agent the same docs with search, plus `one check`, `one verify` and `one capture`. One 3 is not One 2, Vite, Metro or React Native, so look an API up before you use it.

## Write HTML and CSS

- Build screens from HTML elements (`main`, `section`, `header`, `nav`, `button`, `input`, `ul`, `a`, `img`). Style them with camelCase inline styles typed as `One.CSSProperties`, with CSS files, or with `style()` classes from `one`. CSS variables and `light-dark()` work on every platform.
- Never import React Native components (`View`, `Text`, `Pressable`, `ScrollView`, `FlatList`, `StyleSheet`).
- A shared file runs on every platform. Code that needs `window`, `document` or `navigator` goes in a `*.web.tsx` file. Code for one native platform goes in `*.ios.tsx`, `*.android.tsx` or `*.macos.tsx`, imported without the suffix.
- Files in `public/` load from a root path, such as `<img src="/poster.png">`, on every platform. iOS, Android and macOS builds copy all of `public/` into the app, so keep big web-only files out of it or list the files the app uses in `native.public` in `one.config.ts`. `one check` warns past 25 MB, 500 files, or any file over 1 MB.
- Pad the top and bottom of a screen with `env(safe-area-inset-top)` and `env(safe-area-inset-bottom)`, or use `SafeArea.View` from `one/ui`.
- Keep `tsconfig.json` on One's app preset. It is what flags browser-only code in shared files.

## Use one/ui and One

- Import controls such as `import { Dialog } from 'one/ui'` and use `<Dialog.Root presentation="adaptive">`. See `.one/docs/app-model.md` for the catalog.
- `One.*` holds device services: haptics, notifications, purchases, passkeys, storage, the clipboard, speech and more. They throw a `One.Error`, and failures worth handling have their own class: `catch (error) { if (error instanceof One.Purchases.ConnectionError) … }`. Closing a prompt or picker resolves with a status instead. See Errors in `.one/docs/native.md`.
- For data, a route's `loader` export and `+api.ts` routes work with any backend, and `one/data` gives typed SQLite schemas and migrations. See `.one/docs/data.md`.
- Drive continuous motion with `useValue` from `one/values` and the `motion` prop, and drags with `useGesture` from `one/gestures`. Neither re-renders React.
- Move heavy work off the UI thread by starting a top-level `export async function` with `'use background'`.

## Make native apps look native

When the app should look like a Mac, iPhone or Android app, use the platform's own components for its chrome and controls, and keep HTML and CSS for the content. `.one/docs/native-components.md` lists them.

- macOS: windows and the menu bar in `routes/_desktop.ts` and `routes/_commands.ts`, the router's `Split` for a sidebar and `Stack.Toolbar` with `placement="left"` or `"right"` for the window toolbar, and `macOS.Button`, `macOS.Toggle`, `macOS.SegmentedControl`, `macOS.PopUpButton` and `macOS.Image` from `one/macos` in `*.macos.tsx` files.
- iOS: SwiftUI controls from `one/ios` (`iOS.List`, `iOS.Toggle`, `iOS.Picker`, `iOS.NavigationStack`) in `*.ios.tsx` files.
- Android: Compose controls from `one/android` in `*.android.tsx` files.
- `Menu`, `Dialog`, `Sheet` and `Popover` from `one/ui` already present natively on every platform.

## Check every change

1. `one check` reports JSX, CSS, import and type errors for every platform. Fix all of them before you run or build.
2. `one test` runs the `*.one.test.ts` files, written with `import { expect, open, test } from 'one/test'`. Use `one test --grep <pattern>` (or `-g`) to run cases whose names match a regular expression.
3. `one verify` builds the production web app, runs the tests, and audits every static page and one path per dynamic route in light and dark.
4. `one capture <path>` saves a PNG of a route so you can look at what you changed. Add `--target ios` with `--app` and `--device` for an iOS simulator.

`one dev` runs the app with hot reload. `one build --target ios-simulator` builds a native app; the other targets are in `.one/docs/one-build.md`.
