---
title: "Installation"
description: "What the One installer does, where One keeps its files, how to update or remove it, and what one create writes."
---

One is a single compiled binary with no runtime dependencies, React included. [Quick start](quick-start.md) is the shortest path to a running app.

## Requirements

| To do this | You need |
| --- | --- |
| Run `one` and build for the web | An Apple Silicon Mac, Linux on `x64` or `arm64`, or Windows on `x64` |
| Build iPhone, iPad, and Mac apps | An Apple Silicon Mac with Xcode |
| Build Linux apps | Linux on `x86_64` |
| Build Windows apps | Windows on `x64` |
| Run and build [Android apps](guides-android-native.md) | Linux on `x86_64`, Windows on `x64` (with WSL 2), or an Apple Silicon Mac on macOS 13 or later |

## Install

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

On Windows, run this in PowerShell:

```powershell
irm https://onestack.dev/install.ps1 | iex
```

The installer downloads the binary for your machine, verifies its SHA-256 checksum, puts it at `~/.local/bin/one`, and adds that folder to your shell profile if it is not on your `PATH`. It needs no Node, Bun, npm, or sudo. To read the script first, replace `| sh` with `| less`. On Windows the binary is `%USERPROFILE%\.local\bin\one.exe`, the folder joins your user `PATH`, and no administrator rights are needed.

Set these variables before running the installer (`$env:ONE_VERSION = '<version>'` in PowerShell):

| Variable | Effect |
| --- | --- |
| `ONE_VERSION` | Install this version instead of the newest |
| `ONE_CHANNEL` | Follow this release channel |
| `ONE_CLI_PREFIX` | Install under this folder instead of `~/.local` |
| `ONE_NO_MODIFY_PATH=1` | Leave your shell profile alone |

## Where One keeps files

| Path | Holds |
| --- | --- |
| `~/.local/bin/one` (`one.exe` on Windows) | The binary |
| `~/.one/native/` | Native build support, downloaded the first time you build or run a native target |

Set `ONE_HOME` to move `~/.one`.

The npm `one` command runs the installed executable. Set `ONE_CLI_PREFIX` when you install One outside `~/.local`.

## Update and remove

```sh
one upgrade            # install the newest release on your channel
one upgrade --check    # only report whether one exists
one upgrade --to <version>
```

On Windows an upgrade leaves the previous copy as `one.exe.old` until the next one, because Windows cannot delete a running program.

### Release versions

A patch release (3.6.1) only fixes bugs. A minor release (3.7.0) adds features and keeps existing apps working. A major release changes or removes something apps rely on, and its notes say what to change. Each release's notes on [GitHub](https://github.com/onejs/one/releases) group its features, fixes, performance work and docs changes, and link the issues they address.

### Pinned versions

To match a specific release locally or in automation:

```sh
one upgrade --to <version>
```

For a fresh machine without `one` installed yet, pass the same version to the installer:

```sh
ONE_VERSION=<version> curl -fsSL https://onestack.dev/install.sh | sh
```

Each published commit carries a pin manifest (`one-native/pins/<sha40>.json`) naming the matching native compiler, platform runtimes, and compiled UI control bundles, so native builds automatically use the artifacts built for that One revision. To move forward, run `one upgrade` (or `one upgrade --to <newer-version>`).

To remove One, delete `~/.local/bin/one` and `~/.one`, then remove the `# One CLI` lines from your shell profile, or One's folder from your user `PATH` on Windows.

## What one create writes

```sh
one create my-app
```

- `routes/index.tsx`, the web layout in `routes/_layout.web.tsx`, and `components/Home.tsx`
- `tests/home.one.test.ts`, which `one test` runs
- `one.config.ts`
- `tsconfig.json`, extending the types in `.one/types/`
- `AGENTS.md`, instructions for coding agents
- `.one/types/`, the portable JSX and environment types
- `.one/docs/`, the full documentation for local lookup and `one mcp`

There is no `package.json` and no `node_modules`: the binary carries the framework. Add a `package.json` when your app needs packages from npm.

To create an app drawn on a canvas instead, pass `--template stage --runtime <companion-directory>`. See [Stage and skins](stage-and-skins.md).

## Native apps

`one dev --target ios-simulator` and `one dev --target macos` build, open, and hot-reload the app while you work. `one build --target <target>` makes a standalone app in `.one/native/<target>/`:

```sh
one build --target ios-simulator
one build --target macos
open .one/native/macos/*.app
```

The first native run downloads the build support that matches your `one` version and verifies it. See [one build](one-build.md) for every target and [Native capabilities](native.md#build-targets) for what each needs.

## Single-file mode

You do not need `one.config.ts` or a `routes/` folder. Put an `index.tsx` in an empty directory and run `one dev`, `one check`, or `one build`.

## Next steps

- [App model and One UI](app-model.md): HTML, CSS, `UI.*` controls, and `One.*` services
- [Routing, loaders, and deployment](routing.md): file routes, render modes, and deploy targets
- [Native capabilities](native.md): iOS, macOS, Android, and Linux builds and device APIs
- [Testing, verification, and MCP](testing.md): `one test`, `one verify`, and `one mcp`
