# Native Bun engine

One v3's native toolchain lives here. It emits plain scripts for Bun's embedded
JavaScriptCore, with the same module loader in development and release. One v2
continues using its existing native bundler.

`createNativeDevServer` from `@one/native-engine/server` accepts `root`, `entry`,
`platform` and a task-owned `cacheDir`. It serves `/native.bundle`, `/native.map`
and the `/native.hot` WebSocket. Set `host` and `serverUrl` when the native host
connects over the network. The host installs `WebSocket`, timers, `performance`,
`queueMicrotask`, and `globalThis.__oneNativeHost` with `reload()` and
`error(message)` before evaluating the bundle on its app thread.

`createNativeDevRoutes` serves the same requests inside another Bun server: pass
it each request with an upgrade callback and its `native` sockets. `one dev`
mounts them in the web development server, so native apps and the hosted preview load from
the web app's port; the native engine starts on the first native request.

`/native.bundle?host=peach` serves the build the hosted preview runs in the browser: the
same app compiled against the preview's browser core and its production React, wrapped
as a Metro bundle. It is built on its first request, rebuilds as sources
change, and its clients on `/native.hot?host=peach` reload on each change.
`peach open` adds `host=peach` to a `/native.bundle` URL that names no platform.

`createNativeDevEngine` provides the same bundle without owning an HTTP server.
`onUpdate` receives patch scripts or compilation errors. `getSourceMap(sourceURL)`
returns the exact indexed map for an emitted bundle or patch. Each script has a
distinct `one-native://` source URL. Call `close()` to stop watchers and remove
the engine's private cache folder.

`createWebDevServer` from `@one/native-engine/web` serves One SSR routes, API
routes, public assets and a browser client. React DOM and OneDOM roots use Fast
Refresh. OneDOM reloads when a mounted component requires a state reset. The
server uses the same module graph and refresh runtime as native, with browser
resolution and Bun's browser handling for Node built-ins and CSS modules. Styles are
installed by the browser client. Supply separate client and server
environment values, a task-owned `cacheDir`, and the patched Bun compiler;
`close()` stops its server and watchers.

The Bun CLI compiles modules in batches with dependencies external; each batch
takes the statically reachable graph of the modules the last one found. iOS
builds keep compiled modules in `cacheDir` keyed by their source, so a restart
compiles only what changed. Native
resolution selects platform files and import/require export conditions. The
loader owns CommonJS cycles, asynchronous literal imports and React Refresh
boundaries. A failed build leaves the running graph intact. Missed updates,
server restarts and updates that reach the app entry request a reload.

`plugins` accepts the shared `CompilerPlugin` interface from `@one/bundler`.
Resolve hooks can supply files or virtual entries. Load and transform hooks run
through the same pipeline as the Bun server adapter; native builds compose their
source maps and watch files. Virtual importers use `one-virtual:<id>`. Native
modules must resolve into the bundle, and asset plugins must produce JavaScript.

## Style compilation

The shared Bun pipeline extracts literal React Native styles before React
Compiler runs. Native builds embed ABI record bytes for literal entries in
`StyleSheet.create` and literal styles on React Native host elements. The
original objects remain available to style composition and inspection.

Web builds extract literal `style()` declarations into CSS classes.

The Oxc React Compiler runs for app TypeScript on web, Android, Mac and iOS
(including iOS release builds, preserving TypeScript syntax for Bun AoT).
Use `react.compiler` to limit which files the compiler optimizes.

To build TypeGPU shaders written in TypeScript, install `typegpu` and set
`typegpu: true` in `one.config.ts`.

## Production bundles

`buildNativeBundle` emits production code without the refresh client.
It also retains an `aot` source graph before JavaScript lowering. Release resolution
selects packages' shipped TypeScript sources from their declared source roots.
`compileNativeRelease` writes that graph with resolved module edges and passes its
TypeScript entry directly to `bun compile`, including JSX runtime identity and
the production defines. Its output includes a source inventory and compiler
report. The compiler process needs `NODE_ENV=production`; its `--production`
flag alone does not select the production JSX runtime in the pinned engine.
The generated tsconfig uses `noCheck` to skip implementation diagnostics while
preserving annotations for AoT. Source selection requires published physical
TypeScript files; embedded source-map bodies alone do not supply a module graph.
`compileNativeRelease` from `@one/native-engine/release` accepts that bundle,
`engineDir`, `platform` (`iphoneos` or `iphonesimulator`), `outDir`, and
`deploymentTarget`. The compiler and runtime come from the same published engine
directory. It returns `frameworksDir` with signed Bun and BunCompat frameworks,
and `marker` for the bundle resource. The host calls `bun_embed_create`,
`bun_embed_run_entry` and `bun_embed_tick`; development source uses
`JSEvaluateScript` in that same Bun context.
The release assembler keeps the compiled program in BunCompat's
`__TEXT,__bun`, preserving the published engine's App Store segment and ICU
handling. Its Mach-O template and extraction code is TypeScript.

Run the focused integration proof with
`bun scripts/ops/one-native-engine-proof.ts --bun <compiler> --output <task-scratch-directory>`.
The compiler needs the named default hook binding repair described in the gap
report; stock Bun 1.4.4 fails that route shape.
Coverage, remaining gaps and measurements are recorded in
[`plans/one/one-v3/bun-native.md`](../../plans/one/one-v3/bun-native.md).

## Hosted preview readiness

The packaged One tenant publishes `one-peach-first-frame` after its first app
commit, the GPU submission completing, and two display callbacks. Wait for
that selector before taking a capture.
