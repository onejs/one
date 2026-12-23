---
title: "How the runtime works"
description: "Inside One's engine: main-thread React on a custom reconciler, ahead-of-time Bun compilation, a columnar C++20 layout/CSS/scene core, parallel off-thread work, a compiled value-kernel VM, and real platform controls."
---

One is a hybrid cross-platform engine, not a WebView wrapper or an async bridge to React Native. You write one React codebase with semantic HTML and CSS. On the web it renders straight to the DOM. On iOS, macOS, Android, and Linux, a shared C++20 core handles CSS, layout, hit-testing, gestures, animations, and GPU drawing alongside real platform controls (UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK) inside the same view tree.

## Why React runs on the main thread

Traditional cross-platform frameworks put JavaScript on a separate background thread and serialize UI mutations over an asynchronous bridge. That separation protects the UI thread from slow JavaScript, at the cost of a permanent 1–2 frame tax on every tap, scroll-linked header, keyboard frame, and synchronous measurement (`getBoundingClientRect()`, focus changes, interactive dismissal).

One flips the architecture: **JavaScript runs synchronously on the UI main thread** inside an embedded **Bun / JavaScriptCore** runtime (JIT or interpreted in development with ~58 ms iOS hot reload; compiled ahead of time to native machine code in release builds).

Running React on the main thread eliminates bridge serialization latency and blanking flashes on fast flings, because input, React reconciliation, layout, and platform view updates can finish inside a single frame. That works at 120 Hz only because everything expensive is pushed *off* the JS main thread — into a custom frame-budgeted reconciler, C++ parallel job pools, a compiled animation/value bytecode VM, off-main-thread drawn list rows, and `'use background'` workers.

## Two hosts, one source tree

| Layer | Web | iOS / macOS / Android / Linux |
| --- | --- | --- |
| Bundler | Bun | Bun |
| JavaScript engine | Browser engine | Embedded Bun / JavaScriptCore on the UI thread (AOT machine code in release; JS for OTA updates) |
| React reconciler | One custom reconciler (or DOM) | One custom reconciler with native frame-clock scheduler |
| Markup & styles | Browser DOM & CSS | Columnar C++20 scene core, build-time binary `.pcss`, parallel Flexbox/Grid/Block/Inline layout |
| Controls & chrome | Accessible DOM primitives | Real UIKit, SwiftUI, AppKit, Material 3 / Compose, and GTK controls |
| Motion & signals | `one/values` | Compiled bytecode kernel VM evaluated natively on display-link ticks (0 JS per frame) |
| Graphics & 3D | Canvas 2D & WebGPU | Skia 2D Canvas, Metal / Vulkan WGSL shaders, and `one/game` 3D scenes |
| Platform escape hatch | `*.web.ts(x)` + full DOM | `*.ios.tsx`, `*.macos.tsx`, `*.android.tsx`, `*.swift`, and `*.kt` routes |

## The custom React reconciler

One replaces stock `react-reconciler` with a ground-up concurrent reconciler (`packages/one-v3/src/react-runtime/`) built directly around One's host contract and native frame clock:

- **Faster and smaller**: In paired microbenchmarks against stock React 19.3 on Bun 1.4.4 (same in-memory host, 40 iterations), One's reconciler is **2.86× faster** on mount/unmount (0.076 ms vs. 0.218 ms), **2.73× faster** on 50-level deep state updates (0.029 ms vs. 0.079 ms), **2.69× faster** on sparse sibling updates (0.016 ms vs. 0.042 ms), **58% smaller** minified (58.8 KB vs. 139.0 KB), and retains **20% less heap** per 128-node list and **3.45× fewer bytes** after unmount.
- **Native frame-clock scheduling**: The native host exposes a C++ frame-clock scheduler directly to JavaScript. Yield checks are amortized: each turn is told its time, React reads its own clock after a component or an effect, which can take any time, and the host is asked every 8 work units, so asking whether to yield never costs more than the fibers themselves.
- **Tight frame budgets for 120 Hz**: Virtualized list row preparation runs inside a dedicated transition lane with a `0.75 ms` render slice budget, commits target `0.6 ms`, and resumed slices leave a `3 ms` frame margin for native layout and presentation so urgent taps interrupt background list work cleanly.
- **Zero-scan commit fast paths**: Bitflags (`DirectText`, `Unchanged`, `HasEffects`, `HostPropsChanged`) let commits skip hook scans and unchanged subtrees completely, while `BoundText` wires reactive values straight to host text nodes.

## Binary commit stream and columnar C++20 scene core

Mutations never cross a JSON bridge or per-property RPC:

- **Packed binary op stream**: React commits encode tree mutations into a flat `uint32` op-code buffer (`create`, `insert`, `style`, `text`, `image`, `scroll`, `list`, `listBind`, `cssElement`, `cssSheet`, `instantiateTemplate`, `accessibility`, `focus`, `vector`, `activityVisibility`).
- **Static subtree templates (`instantiateTemplate`)**: Repeated static subtrees compile once into compact byte templates and stamp out whole node hierarchies in a single native op.
- **Columnar Structure-of-Arrays (SoA) node table**: Scene node state is stored in cache-friendly typed columns partitioned by access frequency (`dense`, `sparse`, `packed` bitfields, and `text`) with `RecordEffect` dirty masks (`paintInputs`, `hidden`, `clipped`, `promoted`, `selection`). Hot layout and paint passes walk contiguous memory instead of chasing heap-allocated objects.
- **Direct numeric hot-ops**: Per-frame native queries (scroll steps, drag samples, hit queries, transition fractions, animation clocks) dispatch through a flat numeric op-code table with zero string or object-handle conversion.

## Threading and parallelism map

Because JavaScript stays on the main thread, the engine aggressively moves heavy native and application work onto dedicated threads and OS queues:

| Thread / Pool | Work performed |
| --- | --- |
| **UI main thread** | Bun / JSC + One custom reconciler, synchronous hit-testing & input routing, lightweight platform view mutations, and `CATransaction` / AppKit / Android / GTK commits. |
| **OS interactive parallel job pool** (`QOS_CLASS_USER_INTERACTIVE` GCD on Apple; native worker pool on Android/Linux) | Parallel Flexbox / Grid / Block / Inline subtree layout; parallel CoreText / HarfBuzz text shaping and glyph rasterization; parallel image decoding and striped resampling; parallel layer-style and scroll-child preparation. |
| **Off-main-thread drawn list rows** (iOS `UITableView` host) | Static row view hierarchies stay mounted off-screen on a shelf and rasterize off the main thread into one backing layer ahead of cell attachment, preserving full hit-testing, gesture proxies, and accessibility — and promote transparently back to live views whenever UIKit needs them (such as context menu previews). |
| **Display-link / compositor tick** | Native evaluation of `one/values` bytecode kernels, CSS animations/transitions, springs, decay physics, scroll-linked transforms, and keyboard frame tracking — zero JS callbacks per frame. |
| **`'use background'` JS worker pool** | Compiler-extracted top-level `export async function` workers run JSON/Markdown parsing, sorting, filtering, diffing, and crypto on isolated Web Workers (web) or a persistent pool of up to 2 native JS workers (iOS/macOS/Android; on Linux they run on the main thread). |

## `one/values`: compiled bytecode kernels and fine-grained signals

`one/values` serves two roles from one API:

1. **Zero-JS 120 Hz motion**: Numeric and color values (`useValue`, `useInterpolate`, `Values.add`/`multiply`/`clamp`, `Values.spring`/`timing`/`decay`, `useScrollOffset`, `useKeyboardValues`, `useWindowValues`) compile into a flat, dependency-ordered **bytecode IR** (`kConst`, `kInput`, `kAdd`..`kDiv`, `kPresentationSpring`, `kSampledCurve`, `kInterpolate`, `kInterpolateColor`, `kIosPixelRound`, etc.). Constants fold once at compile time; on each display tick, an inlined C++ loop evaluates the kernel directly into layer transforms, opacity, colors, or shader uniforms with **0 JavaScript execution and 0 React renders**.
2. **Fine-grained UI signals**: `Values.value<T>` works for arbitrary values (`string`, `boolean`, objects) with `Values.derive`, glitch-free `Values.batch`, `useDerive`, and `useCurrent`, alongside built-in [`useRouteValues()`](hooks-useRouteValues.md) and [`useWindowValues()`](hooks-useWindowValues.md). Subscribing leaf list rows to `useCurrent(useDerive(() => pathname.get() === href, [pathname, href]))` updates only the two affected rows during pointer-down sidebar scrubbing or tab switches, keeping the sidebar and `UI.VirtualList` at zero re-renders.

## Native CSS, layout, Markdown, and GPU compositing

- **Native CSS & layout parity**: Stylesheets compile at build time into binary `.pcss` records with integer property IDs and indexed selectors. The C++ core implements Block, Inline, Flexbox, CSS Grid, Floats, `light-dark()`, CSS custom properties, transitions, keyframe animations, filters, blends, and masks — passing **203 / 224 (90.6%)** on the WPT app CSS suite (ahead of Chromium 156 at 200 / 224) and scoring **211.2% geometric mean** of Safari WKWebView across all 14 MotionMark 1.3 stages on iOS without a WebView.
- **Hybrid native controls + custom drawing**: Screens mix real platform tables (`UITableView` with native selection, swipe actions, and swipe-back deselection), native navigation stacks/tabs/split views (`Stack`, `Tabs`, `Split`), and native menus/sheets with Skia 2D `UI.Canvas`, Metal/Vulkan WGSL `UI.Shader`, and backdrop glass effects in one unified layer tree.
- **Built-in C++ Markdown engine**: Native Markdown parsing, syntax highlighting, and inline paragraph shaping render a 2.4 MB document on Frame 1 in **252 ms** on macOS (compared to 1,302 ms in AppKit `NSTextView`).

## Measured end-to-end results

See [Benchmarks](benchmarks.md) for full methodology, devices, and raw tables:

- **120 Hz heavy-list fling (iPad Pro)**: locked **120.0 / 120.0 callbacks/s** at **8.45 ms p95** and 78–92% of 1 core (vs. Exact at 111–118/s, 11–15 ms p95, 132–143% CPU).
- **Heavy-list cold launch (iPad Pro, unbaked)**: **390 ms / 44 MB** vs. UIKit 563 ms / 51 MB, Exact 517 ms / 44 MB, and React Native 1,682 ms / 149 MB.
- **10,000-message chat 64-gesture scroll (iPad Pro)**: **26–33 ms p95** at 58–61% CPU vs. React Native 59–65 ms (110–117% CPU) and Exact 122–138 ms (85–90% CPU).
- **Web production build & HMR**: **0.695 s** SignalDesk build (vs. TanStack Start 1.14 s, Next.js 16.5 2.77 s) and **22–49 ms** warm HMR on web (**58 ms** on iOS).

## Standalone native vs. React Native compatibility

One builds for its standalone native host by default (`native.reactNative: false`), which keeps startup fast and React Native's packages out of the app.

To move an existing React Native app over gradually, turn on the compatibility host:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  native: {
    reactNative: true,
  },
} satisfies OneProjectOptions
```

React Native screens and HTML and `one/ui` screens then share one tree on iOS while you convert leaf components. When nothing imports React Native, remove the line to go back to the standalone host. See [Upgrade from One v2](upgrade.md).

## Built for people and coding agents

The boundary between what runs everywhere and what does not shows up while you write code, not at build time.

| Tool | What it checks |
| --- | --- |
| Strict portable types | One's app preset limits shared files to 88 HTML elements, 18 SVG elements, `One.CSSProperties`, and 54 portable DOM and observer globals. Browser-only code goes in `*.web.ts(x)` with the web preset. See [TypeScript](typescript.md). |
| `one check` | Checks JSX elements, attributes, CSS properties and selectors, `'use background'` functions, cross-environment imports, and TypeScript in one command. |
| `one test` and `one verify` | One `*.one.test.ts` file runs headless, in Chromium, on the iOS Simulator, on macOS, on Android, or on Linux with `app.clock.advance()`. `one verify` builds for production and audits accessibility, layout overflow, 200% text size, and scroll frame time. |
| Docs, `AGENTS.md`, and `one mcp` | Every `one create` app includes local docs in `.one/docs/` and an `AGENTS.md`. `one mcp` exposes docs search, `one check`, `one verify`, and dev-menu feedback reports (also readable with `one feedback`). |

## Next steps

- [Benchmarks](benchmarks.md) — full cross-platform numbers across iOS, macOS, Android, Linux, and web
- [Background workers and profiling](guides-background-and-profiling.md) — `'use background'`, `one/values`, render highlights, and `One.Profiler`
- [CSS: The Good Parts](css-the-good-parts.md) — how stylesheets compile, what works natively, and what is left out
- [App model and One UI](app-model.md) — HTML elements, `UI.*` controls, overlays, and `VirtualList`
