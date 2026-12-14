# One

The fastest cross-platform framework: native apps and the web from one binary.

One runs React on its own engine. Apps compile to machine code on Bun's ahead-of-time engine, combine real UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK controls with HTML/CSS, Skia 2D Canvas, and WGSL shaders across iOS, macOS, Android, and Linux, reach native OS APIs directly, and ship the same code to the web.

[Website](https://onestack.dev) · [Documentation](https://onestack.dev/docs) · [Quick start](packages/one/docs/quick-start.md)

## Install

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

The installer puts the standalone `one` binary in `~/.local/bin` with no Node, Bun, npm, or sudo required (Apple Silicon macOS and Linux `x64`/`arm64`). Run `one upgrade` to update.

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

`source/` is a snapshot of each release. Check changes to the TypeScript packages with `bun scripts/check.ts`. The macOS, iOS and Android hosts can't be built from this repository yet, because their build needs native inputs and scripts that aren't published. For a native change, open a pull request that says how you tested it. Maintainers build the hosts, test the change end to end, and carry it into a release with credit.

## License

[MIT](LICENSE).
