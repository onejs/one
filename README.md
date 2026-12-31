# One

One is a React framework for websites, web apps and native apps. You write HTML, CSS and React. On the web it renders ordinary DOM, with static pages, server rendering and API routes. On iOS, macOS, Android and Linux the same pages run as native apps with real system controls and no WebView.

Use it for the web alone with `native: false`, or build the web and native apps from one codebase. It works with any backend and does not need Tamagui or a sync engine.

[Website](https://onestack.dev) · [Documentation](https://onestack.dev/docs) · [Quick start](packages/one/docs/quick-start.md)

## Install

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://onestack.dev/install.ps1 | iex
```

The installer puts the standalone `one` binary in `~/.local/bin` with no Node, Bun, npm, or sudo required (Apple Silicon macOS, Linux `x64`/`arm64` and Windows `x64`). Run `one upgrade` to update.

## Quick start

```sh
one create my-app
cd my-app
one dev
```

Run natively on Apple Silicon macOS with Xcode:

```sh
one dev --target ios-simulator
one dev --target macos
```

## Capabilities

| Capability | Details |
| --- | --- |
| Compiled to machine code | Release builds run on Bun's ahead-of-time engine instead of an interpreter and support over-the-air updates. |
| Hybrid native and custom rendering | Real UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK controls alongside HTML/CSS rendering, Skia 2D Canvas, and WGSL shaders in the same tree, with no WebView or JS bridge. |
| Complete native APIs | 45+ native controls and 60+ device services including purchases, passkeys, notifications, on-device AI, and widgets, plus Swift or Kotlin routes when needed. |
| Fast on the web | Renders straight to the DOM with server rendering, static generation, or SPA per route. |
| Web standards | Semantic HTML and CSS, including Tailwind v4, run on every platform. |
| Single binary | Routing, loaders, desktop windows, OTA updates, tests, and coding-agent tools (`one check`, `one verify`, `one mcp`) in one tool. |

## Repository layout

- `packages/one`: the published `one` npm package and documentation ([packages/one/docs/README.md](packages/one/docs/README.md)).
- `source/`: framework packages and the C++ core engine source at the release commit.
- `release/manifest.json`: SHA-256 digests for every standalone binary and native runtime archive in the release.

## Contributing

`source/` is a snapshot of each release. Check changes to the TypeScript packages with `bun scripts/check.ts`.

To run the React runtime conformance suite, run `bun install` in `source/`, then `bun run test:react-runtime` in `source/packages/one-v3`. If you fix a rendering or reconciler bug, add a case that reproduces it to `source/packages/one-v3/test/react-runtime/conformance.test.tsx` in the same pull request.

### Building One from source

`source/` holds everything that builds One's CLI, framework and native runtimes. Prebuilt inputs that take hours to compile (the Bun engine hosts and the Linux VM kernel) download from One's release origin and are checked against the SHA-256 digests in `source/packages/peach-engine/scripts/public-prebuilts.json`.

You need:

- [Bun](https://bun.sh).
- Skia's upstream checkout at `~/builders/skia`, at the `skiaUpstreamRevision` in `source/packages/peach-engine/vendor/canvaskit-revisions.json`, with its dependencies synced (`python3 tools/git-sync-deps`). This also fetches emsdk at the pinned `emsdkRevision`.
- For Android, on Linux x64: JDK 21, CMake 3.22 or later, and an Android SDK with NDK 27.1.12297006, with `ANDROID_HOME` set.
- For Apple platforms, on macOS: Xcode.

The build hashes the files Git tracks, so build from `source/` as its own repository:

```sh
cp -R source ~/one-source && cd ~/one-source
git init -q && git add -A && git commit -qm source
bun install
```

1. On Linux, build the Android runtimes. They're stored under `~/builders/cache/one-v3-release/runtimes`.

   ```sh
   bun scripts/ops/one-v3-release/produce.ts /tmp/one-out --android
   ```

   The Linux runtime builds the same way with `--linux`, on a machine with the packages in `scripts/ops/one-v3-release/linux-host.Dockerfile`.

2. Copy `~/builders/cache/one-v3-release/runtimes` to the same path on the Mac.
3. On the Mac, build the web framework, the CLI, the iOS and macOS runtimes, the Stage runtime and the native compiler:

   ```sh
   bun scripts/ops/one-v3-release/produce.ts /tmp/one-out
   ```

For a native change, open a pull request that says how you tested it. Maintainers build the hosts, test the change end to end, and carry it into a release with credit.

## License

[MIT](LICENSE).
