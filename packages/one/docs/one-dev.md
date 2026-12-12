---
title: "one dev"
description: "Run the Bun-backed One development server with instant route compilation, hot reload, and generated route types."
---

Start the development server in the project folder:

```bash
one dev
```

A folder holding only an `index.tsx` is enough. One writes its TypeScript declarations to `.one/types/` and its docs to `.one/docs/`, then serves the route.

## Options

```bash
one dev [options]

--root <directory>    # project root (default: current directory)
--port <number>       # port to listen on (0 picks an open port)
--target <target>     # ios-simulator | ios | macos | android | android-x86_64 (default: web)
--device <id>         # simulator (default: the booted one), paired iPhone or ADB serial
--provisioning-profile <file> # development profile for --target ios
```

`server.host`, `server.port` and `server.https` in `one.config.ts` set the same things. See [Configuration](configuration.md#server) and [Environment](environment.md).

## What one dev does

- Finds routes in `routes.ts`, `routes/` (or `app/`) or the project root, and writes `routes.d.ts`.
- Compiles TypeScript, JSX, `style()` classes, PostCSS and Tailwind stylesheets, and `'use background'` workers with Bun as they are requested.
- Runs SSR and SSG loaders on the server, and runs them again when a file passed to `watchFile()` changes.
- Serves the web [Dev Tools](dev-tools.md) (Alt+Space) and the Source Inspector, and saves dev-menu feedback to `.one/feedback/`.

Restart `one dev` after changing where routes come from, such as adding `routes.ts` or changing `routesDirectory`.

## Native development

On an Apple Silicon Mac with Xcode, run:

```sh
one dev --target ios-simulator
```

One uses a running iOS simulator or starts an available iPhone simulator.

To develop on macOS, run:

```sh
one dev --target macos
```

To develop on Android, set `ANDROID_HOME` to the Android SDK and run, on Linux x86_64 or an Apple Silicon Mac:

```sh
one dev --target android         # an arm64 device or emulator
one dev --target android-x86_64  # an x86_64 emulator
```

One uses the connected device or emulator, or starts the first emulator the SDK lists, and reaches the dev server through `adb reverse`. Until `native.app.android.applicationId` is set, the development app uses the identifier iOS derives from the app name.

The first run downloads what the build needs, then opens the app. Leave the command running while you edit. Saving a file updates the open app. On iOS, editing an imported Swift module rebuilds and reinstalls the app. Restart the command after changing other native modules or app configuration.

Set `native.app.ios.bundleId` and connect a paired iPhone that can reach your Mac over the network. If several phones are connected, choose one with `--device <udid>`. One looks for a matching development profile in Xcode’s provisioning folders. Pass `--provisioning-profile <file>` to choose a specific profile.

```sh
one dev --target ios
```
