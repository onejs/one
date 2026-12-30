---
title: "one build"
description: "Compile production web server bundles, static exports, and native apps with One."
---

`one build` compiles the app for production:

```bash
one build
```

## Options

```bash
one build [options]

--root <directory>    # project root (default: current directory)
--outdir <directory>  # output directory (default: dist, or .one/native/<target>)
--base-path <path>    # URL path prefix for web assets and routes
--target <target>     # server runtime: bun (default) | node | workerd
                      # native: ios | ios-simulator | macos | android | android-x86_64 | linux | windows
--runtime <directory> # an unpacked native runtime instead of the pinned one

# macOS releases
--signing-identity <name>      # code signing identity (default: ad hoc)
--provisioning-profile <file>  # provisioning profile to embed
--entitlements <plist>         # entitlements file
--version <version>            # release version, MAJOR.MINOR.PATCH
--build-number <number>        # release build number
--update-feed <url>            # update feed, an HTTPS URL ending in appcast.xml
--package-only                 # stop after the signed disk image

# Android releases (also --version and --build-number)
--signing-key <keystore>       # sign with this keystore and also write app.aab

# Windows packages (also --version)
--signing-identity <name>      # code signing certificate in the Windows certificate store
--update-feed <url>            # where you host the package, an HTTPS URL ending in .appinstaller
```

## Web server build

Without a native `--target`, `one build` writes the client assets, server entry, API routes, middleware and pre-rendered `+ssg` pages to `dist/`.

By default it writes `dist/server/serve.mjs`, which runs on Bun or Node, and static assets to `dist/assets/`. Choose Cloudflare or Vercel in `one.config.ts`; `web.deploy: 'cloudflare'` builds for workerd whatever `--target` says:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    defaultRenderMode: 'ssg',
    deploy: 'cloudflare', // 'node' | 'cloudflare' | 'vercel'
  },
} satisfies OneProjectOptions
```

Set `ONE_SERVER_URL` in production when native routes or `getURL()` need the public origin. See [Deployment](guides-deployment.md) for Bun, Node, Cloudflare Workers, Vercel and static hosts.

## Static export

A site with only `+ssg` and `+spa` routes needs no server. `one export` writes it to `dist/static/`:

```bash
one export
```

`+ssr` routes, loaders that run per request, middleware and `+api.ts` endpoints need `one build` and a server.

## Parallel builds and security scanning

One renders static pages on worker threads, and after building scans client bundles for secrets. Configure both in `one.config.ts`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  build: {
    concurrency: 4,
    workers: true,
    securityScan: 'error', // boolean | 'warn' | 'error' | { level, safePatterns }
  },
} satisfies OneProjectOptions
```

The scan warns by default. Set `build.securityScan: 'error'` to fail the build when an API key, bearer token or secret assignment appears in client output.

## Native builds

iOS, Android and macOS release builds include the files the app references through asset imports, `require()` and `new URL(path, import.meta.url)`. Asset imports and `require()` return a URL string; read `.href` for the string of a `URL`.

On an Apple Silicon Mac with Xcode, `one build` creates apps for these Apple targets.

| Target | Minimum OS | Where to run the app |
| --- | --- | --- |
| `ios` | iOS 18.0 | A signed app on an iPhone or iPad |
| `ios-simulator` | iOS 18.0 | An iOS Simulator device |
| `macos` | macOS 26.0 | An Apple Silicon Mac |

You can raise the iOS minimum with `native.app.ios.deploymentTarget`. Individual APIs can require a newer OS.

```bash
one build --target ios-simulator --outdir ./build-ios
one build --target ios --outdir ./build-ios-device
one build --target macos --outdir ./build-macos
```

Run `one dev --target ios-simulator` for development. To try the built app, drag its `.app` bundle onto a running Simulator window. Opening it in Finder tries to run it as a Mac app.

A device build also needs signing (`native.app.ios.teamId` and a provisioning profile). See [Native](native.md#build-targets) for what each target needs.

`one build --target android` builds an Android app. With `--signing-key` it signs `app.apk` and the Play upload bundle `app.aab` with your release key. See [Android apps](guides-android-native.md) for the tools it needs and [release builds](guides-android-native.md#release-builds-and-google-play).

On Linux x86_64, `one build --target linux` installs the pinned native compiler and Linux runtime if they are missing, and writes the launcher, GTK addon and app bundle to `.one/native/linux`. Run the launcher in a Wayland session with GTK 4, libadwaita and Vulkan:

```bash
one build --target linux
.one/native/linux/run
```

On Windows x64, `one build --target windows` installs the pinned native compiler and Windows runtime if they are missing, and writes the app to `.one/native/windows`. Open `one-windows-host.exe` there to start it. The folder holds everything the app needs, so copy the whole folder to move it:

```powershell
one build --target windows
.\.one\native\windows\one-windows-host.exe
```
