---
title: "CLI"
description: "Commands and flags for creating, developing, checking, testing, building, and serving One apps."
---

One ships as a single Bun-backed CLI covering project scaffolding, development, type and portability checks, testing, production builds, and agent tooling.

```bash
one <command> [options]
```

Inside a workspace or package install, run `bun run one <command>` or use the npm scripts emitted by `one create`. With a standalone compiled `one` binary, run `one` directly in any directory, even one containing only `index.tsx`. Run `one --help` to list the commands.

## one create

Scaffold a new One project with routing, `one.config.ts`, `tsconfig.json`, `AGENTS.md`, portable types in `.one/types/`, and bundled documentation in `.one/docs/`.

```text
one create <directory> [options]

  --framework <package spec>  Add a package.json that depends on this One package
  --template <default|stage>  default, or stage for an app drawn on a canvas
  --runtime <directory>       Use a local Stage runtime instead of the pinned one
```

## one dev

Start the development server. Works with a full `one create` project or a bare `index.tsx` file. See [one dev](one-dev.md).

```text
one dev [options]

  --root <directory>             Project root (default: current directory)
  --port <port>                  Port to listen on
  --target <target>              Open the app on an iPhone simulator, iPhone, Mac, Android device or Windows PC (default: web)
  --device <device>              Simulator or paired iPhone UDID, or Android ADB serial
  --provisioning-profile <file>  Development provisioning profile for --target ios
```

On startup, `one dev` refreshes `.one/types/`, `.one/docs/`, and `routes.d.ts`, compiles routes on demand with Bun, and hot-reloads changes.

## one check

Run portable HTML, JSX, CSS, import, and TypeScript diagnostics across shared and platform files. See [TypeScript and one check](typescript.md).

```text
one check [options]

  --root <directory>             Project root (default: current directory)
  --target <target>              all (default), shared, web, native, ios, android, macos, linux or windows
  --no-types                     Check source only, without TypeScript
  --format <format>              agent (default) or json
  --fix                          Apply safe JSX attribute renames
  --react-compiler <warn|error>  Also report React Compiler diagnostics, as warnings or errors
```

## one generate

Generate TypeScript route declarations and Swift and Kotlin route bindings in `generated/`.

```text
one generate [options]

  --root <directory>  Project root (default: current directory)
```

## one test

Run `*.one.test.ts` suites authored with `one/test`. See [Testing, verification, and MCP](testing.md).

```text
one test [files...] [options]

  --root <directory>        Project root (default: current directory)
  --target <target>         headless (default), web, ios, macos, android, linux or windows
  --platform <ios>          With the headless target, test the iOS bundle
  --runtime <directory>     An unpacked Stage runtime for headless runs
  --trace                   Capture commit traces (headless target)
  -g, --grep <pattern>      Run tests whose name matches this regular expression
  --fps                     Record frame rate, p95 frame time and CPU
  --json                    Print results as JSON
  --url <url>               Test a web server that is already running (web target)
  --app <path>              An iOS or macOS .app, Android APK, Linux launcher or Windows executable
  --device <device>         iOS simulator UDID or Android ADB serial
  --bundle-id <identifier>  Installed bundle or application ID
  --scheme <scheme>         App URL scheme, for deep links
```

## one verify

Build the production web app, run discovered `*.one.test.ts` suites, and audit `/` at `390px` and `1024px` in light and dark appearance for accessibility, layout overflow, 200% text scaling, uncaught page errors, and scroll frame budget.

```text
one verify [files...] [options]

  --root <directory>  Project root (default: current directory)
  --fps               Record frame rate, p95 frame time and CPU
  --json              Print results as JSON
```

## one capture

Save a PNG of a route to `.one/captures/`. The web target builds and serves the app in headless Chrome, or opens `--url` when a server is already running. The `ios` target opens the route in a development or diagnostics build on an iOS simulator, as `one test --target ios` does, and `--duration` also records an MP4. Simulator recordings hold only the frames where the screen changed.

```text
one capture [path] [options]

  --root <directory>        Project root (default: current directory)
  --target <target>         web (default) or ios
  --duration <seconds>      Also record an MP4 for this many seconds (ios target)
  --url <url>               Capture a web server that is already running (web target)
  --app <path>              A built iOS simulator .app to install
  --device <device>         iOS simulator UDID
  --bundle-id <identifier>  Installed bundle or application ID
  --scheme <scheme>         App URL scheme, for deep links
  --json                    Print the capture as JSON
```

```sh
one capture /settings
one capture /settings --target ios --app .one/native/ios-simulator/MyApp.app --device <UDID> --scheme myapp --duration 3
```

## one build

Compile a production server build to `dist/`, or a native app when `--target` names a platform. See [one build](one-build.md).

```text
one build [options]

  --root <directory>             Project root (default: current directory)
  --target <target>              ios, ios-simulator, macos, android, android-x86_64, linux or windows; or the server runtime: bun (default), node or workerd
  --outdir <directory>           Output directory (default: dist, or .one/native/<target>)
  --base-path <path>             URL path prefix for web assets and routes
  --runtime <directory>          An unpacked native runtime instead of the pinned one
  --signing-identity <name>      macOS code signing identity (default: ad hoc), or a Windows signing certificate
  --provisioning-profile <file>  macOS provisioning profile to embed
  --entitlements <plist>         macOS entitlements file
  --version <version>            macOS, Android or Windows release version, MAJOR.MINOR.PATCH
  --build-number <number>        macOS or Android release build number
  --update-feed <url>            macOS or Windows update feed, an HTTPS URL ending in appcast.xml or .appinstaller
  --signing-key <file>           Android release keystore; also writes a signed app.aab
  --package-only                 Stop a macOS release after the signed disk image
```

## one export

Export static web assets for `+ssg` and `+spa` routes. Each successful export replaces `dist/static/`, so removed routes and assets disappear. A custom `--outdir` receives the validated files and keeps other files already present. Use an empty custom directory when you need an exact snapshot.

```text
one export [options]

  --root <directory>    Project root (default: current directory)
  --outdir <directory>  Output directory (default: dist/static)
  --base-path <path>    URL path prefix for web assets and routes
  --sourcemap           Emit separate browser JavaScript source maps
```

Use `one export --sourcemap` to write `.js.map` files beside browser bundles, split chunks and workers. The JavaScript does not link to the maps. Maps can contain original source code. Upload them to your error tracker and exclude them from public deployment. Use a fresh custom output directory to avoid retaining maps from earlier exports.

## one serve

Serve a production web build produced by `one build`. See [one serve](one-serve.md).

```text
one serve [options]

  --root <directory>    Project root (default: current directory)
  --outdir <directory>  Build output directory (default: dist)
  --port <port>         Port to listen on (default: PORT, ONE_PORT or 3000)
```

`HOST` controls the bind address (default `0.0.0.0`).

## one updates

Create a signed over-the-air update for an iOS or Android release build. On Apple Silicon, the installed or standalone CLI fetches the pinned native compiler if the app needs it. Pass the installed binary’s contract to offer changed modules alongside the whole-app asset. See [Over-the-air updates](guides-ota-updates.md).

```text
one updates publish [options]

  --root <directory>      Project root (default: current directory)
  --target <target>       Platform the update is for (default: ios)
  --out <directory>       Output directory for manifest.json and assets/ (required)
  --signing-key <file>    Ed25519 private key, PEM (required)
  --contract <file>       one-module-update-contract.json from the installed build, for a module update
  --metadata <key=value>  Manifest metadata entry (repeatable)
```

## one feedback

Inspect and resolve in-app feedback reports captured from the iOS dev menu and saved under `.one/feedback/`.

```text
one feedback [list | show <id> | watch | resolve <id>] [options]

  --root <directory>  Project root (default: current directory)
  --all               With list, include resolved reports
  --note <text>       With resolve, what fixed the report
  --json              Print results as JSON
```

```bash
one feedback list [--all] [--json]
one feedback show <id> [--json]
one feedback watch
one feedback resolve <id> --note "<text>"
```

## one mcp

Start a zero-dependency stdio JSON-RPC 2.0 MCP server so coding agents can search bundled docs, run `one check`, run `one verify`, capture routes, and inspect feedback reports.

```text
one mcp [options]

  --root <directory>  Project root (default: current directory)
```

## one upgrade

Upgrade the standalone `one` binary in place with SHA-256 checksum and `--version` verification.

```text
one upgrade [options]

  --check                     Report whether a newer release exists, without installing
  --to <version>              Install this version
  --channel <preview|latest>  Release channel to follow (default: the installed one)
```

## one version

Print the active CLI version. The aliases are `one --version` and `one -v`.

```text
one version
```

## one release

Archive, export, upload, or install a signed iOS app. See [iOS native](guides-ios-native.md).

```text
one release ios [options]

  --root <directory>                 Project root (default: current directory)
  --out <directory>                  Output directory (default: dist/ios)
  --build-number <number>            Build number, a positive integer (required)
  --team-id <identifier>             Apple team ID (default: native.app.ios.teamId)
  --device-app <path>                Release this device app instead of building one
  --install-device <udid>            Sign for this iPhone and install on it
  --prepare-device                   With --install-device, sign and print the app path without installing
  --expected-bundle-id <identifier>  Stop unless the app builds this bundle ID
  --provisioning-profile <file>      Development profile, with --install-device
  --archive-only                     Stop after the Xcode archive
  --export-only                      Archive and export without uploading
  --upload                           Archive, export and upload to App Store Connect
  --app-store                        Allow App Store distribution, not only internal TestFlight testing
```

## one data

Generate and apply `one/data` migrations. See [Data and sync](data.md).

```text
one data <generate [name] | custom <name> | migrate | push | status> [options]

  --root <directory>  Project root (default: current directory)
  --seed              With migrate, also apply seed.ts
  --ts                With custom, also scaffold a TypeScript migration
```

## one profile

Capture a profile of a running iOS app. See [Testing, verification, and MCP](testing.md).

```text
one profile [options]

  --bundle-id <identifier>            App bundle ID (detected when one app runs on the simulator)
  --udid <udid>                       Simulator UDID (default: booted)
  --device <device>                   Physical iOS device UDID
  --scheme <scheme>                   App URL scheme, to reach a physical device
  --duration <seconds>                Capture window in seconds (default: 5)
  -o, --output <directory>            Output file prefix or directory (default: /tmp/one-profile-<time>)
  --source-maps <file>                OneJavaScriptSourceMaps-<uuid>.json or a build directory, to symbolicate
  --telemetry <jsonl>                 With --source-maps, symbolicate saved snapshots; alone, group their spans
  --overlay <mode>                    Floating overlay: on, off or toggle
  --start                             Start profiling without waiting
  --stop                              Stop an active profile and pull its files
  --json                              Print a JSON summary
  --kind <kinds>                      Show spans of these kinds: scroll,navigate,tap,type,sheet,idle
  --route <path>                      Show spans whose route contains this text
  --target <target>                   Show spans whose target contains this text
  --interactions <auto|explicit|off>  Which interactions record spans (default: auto)
```

## one diagnose

Read runtime diagnostics from a running iOS app or saved telemetry.

```text
one diagnose [options]

  --device <UDID>      Capture from the running One app on this iOS simulator or iPhone (UDID)
  --telemetry <jsonl>  Read saved telemetry instead of a running app
  --since <duration>   Limit saved telemetry or crash logs, for example 30m
  --capture <seconds>  Sample the running app for this long (default: 6)
  --json               Print results as JSON
```
