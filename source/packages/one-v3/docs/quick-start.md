---
title: "Quick start"
description: "Install One, create an app, and run it on the web, in the iPhone simulator, and as a Mac app."
---

Install One, create an app and open it in the browser. The same app then runs in the iPhone simulator and as a Mac app. One is a single binary with the compiler, dev server, type checker and test runner inside.

## Install One

The installer puts the standalone `one` binary in `~/.local/bin`. It needs no Node, Bun, npm, or sudo, and runs on Apple Silicon Macs, Linux (`x64` and `arm64`) and Windows (`x64`).

```sh
curl -fsSL https://onestack.dev/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://onestack.dev/install.ps1 | iex
```

Run `one upgrade` to update One and `one --version` to check the installed version.

## Create an app and run it

```sh
one create my-app
cd my-app
one dev
```

`one dev` prints a local address. Open it, then edit `components/Home.tsx` and save: the page updates in place.

`one create` writes the home route in `routes/index.tsx`, its component in `components/Home.tsx`, a test in `tests/`, `one.config.ts`, `tsconfig.json`, and an `AGENTS.md` for coding agents. It also puts portable TypeScript declarations in `.one/types/` and the full docs in `.one/docs/`.

## Build for the web only

Set `native: false` to work on a website or web app without the native checks:

```ts fileName=one.config.ts
export default {
  native: false,
  web: { defaultRenderMode: 'ssg' },
}
```

Pages are static with `ssg`, rendered on each request with `ssr`, or rendered in the browser with `spa`. A file suffix such as `routes/account+ssr.tsx` changes one page. Remove `native: false` when you want a native app too.

## Run it as a native app

On an Apple Silicon Mac with Xcode installed, run the app in an iPhone simulator and leave it running:

```sh
one dev --target ios-simulator
```

For a Mac app:

```sh
one dev --target macos
```

The first run downloads One's native build support, builds the app, and opens it. Subsequent saved edits appear in the running app, as on the web.

For an Android phone or emulator, see [Android apps](guides-android-native.md). For a paired iPhone, see [one dev](one-dev.md#native-development). For Linux, see [Native capabilities](native.md#build-targets).

## Check your work

```sh
one check     # JSX, CSS, import, and type errors for every platform
one test      # the *.one.test.ts files in tests/
one verify    # production build, tests, and accessibility and layout audits
```

## Build it

```sh
one build                         # production web server in dist/
one serve                         # run that build
one build --target ios-simulator  # a standalone native app
```

`one export` writes a static site instead. See [deployment](routing.md#deploy-the-web-app) for hosting and [one build](one-build.md) for every native target.

## Start from a single file

To run without project files, put an `index.tsx` in an empty folder and run `one dev`. One compiles, serves, and hot-reloads it.

```tsx
export default function App() {
  return (
    <main style={{ padding: 32 }}>
      <h1>Hello from One</h1>
    </main>
  )
}
```

`one check` and `one build` work in the same folder.

## Core commands

| Command | Purpose |
| --- | --- |
| `one create <dir>` | Create a new app with a route, a test, types, and the docs. |
| `one dev` | Run the app with hot reload. Add `--target ios-simulator` or `--target macos` to open it natively. |
| `one build` | Build the production web server, or a native app with `--target`. |
| `one serve` | Run the production web build in `dist/`. |
| `one export` | Export a static site (`+ssg` and `+spa` routes) to `dist/static/`. |
| `one check` | Report JSX, CSS, import, and type errors for every platform. |
| `one test` | Run `*.one.test.ts` files headless, on the web, or on iOS, macOS, or Android. |
| `one verify` | Build for production, run the tests, and audit accessibility, layout, and scrolling. |
| `one mcp` | Start an MCP server that gives a coding agent the docs, `one check`, and `one verify`. |
| `one upgrade` | Update the `one` binary (`--check` only reports). |

Every command lists its options with `one <command> --help`.

## Working with a coding agent

- Point the agent at `/skill.md` on this site for a short overview with links into every topic.
- Add `.md` to any docs or native reference URL to get the page as Markdown, for example `/docs/routing.md`.
- In a project, the agent reads `AGENTS.md` and `.one/docs/`, or runs `one mcp`.

Next: [testing, verification, and MCP](testing.md), [data and sync](data.md), and [native capabilities](native.md).
