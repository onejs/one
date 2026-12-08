---
title: "Benchmarks"
description: "Cross-platform benchmarks for One across native iOS, Android, macOS, Linux, Web, browser parity, and coding agents."
---

These results compare One with UIKit, AppKit, Android Views, Jetpack Compose, Exact, React Native, Native Shell, NitroUI, Lynx, Next.js, and TanStack Start on the same apps and machines. Every table names its device, the builds compared, and the date it ran (UTC). All native iOS results below are unbaked signed Release builds with no pre-baked startup plans.

## Summary

<DenseBenchmarkShowcase showFooterLink={false} />

Agent times are a coding agent's whole session building the app, not a test run; see [Coding-agent benchmarks](#coding-agent-benchmarks).

## Native iOS

### Heavy list launch (11-inch iPad Pro, 120 Hz, unbaked)

Signed unbaked Release builds on a physical 11-inch iPad Pro (`iPad8,1`, iPadOS 26.7.3, 834 × 1194 pt, 120 Hz) on 2026-12-06. Measured from process creation to the first full-resolution frame showing both photo tiles (verified visually on Frame 1), medians across forward and reverse run orders with the same native probe binary (`9DB6614B-BCE7-3710-B042-9CD907726633`) across all four arms. One `56522e5be066`; Exact, UIKit, and React Native (Expo) use the unchanged reference sources.

| Heavy list on iPad Pro (fwd / rev) | One | Exact | UIKit | React Native |
| --- | ---: | ---: | ---: | ---: |
| Fresh launch, ms | 413.1 / 367.1 (390.1) | 519.2 / 513.8 (516.5) | 534.1 / 592.2 (563.2) | 1,707.6 / 1,657.2 (1,682.4) |
| Warm relaunch, ms | 352.9 / 368.2 (360.5) | 590.0 / 437.1 (513.6) | 640.0 / 650.7 (645.4) | 1,432.3 / 1,442.2 (1,437.2) |
| Fresh 1st-frame memory, MB | 43.86 / 44.55 (44.21) | 44.42 / 44.42 (44.42) | 51.05 / 51.00 (51.03) | 149.2 / 148.2 (148.69) |
| Warm 1st-frame memory, MB | 44.16 / 44.57 (44.36) | 44.39 / 44.45 (44.42) | 50.92 / 50.91 (50.91) | 147.9 / 148.1 (148.01) |

### Heavy-list fling at 120 Hz

The 10,000-row heavy list flung at +24,000 and −24,000 pt/s by a shared native probe on the same physical 11-inch iPad Pro (iPadOS 26.7.3, 120 Hz) on 2026-12-04, forward / reverse run orders. One `d853286f9aad` (unbaked); Exact from reference source `aaab511afde3`.

| Metric (fwd / rev) | One | Exact |
| --- | ---: | ---: |
| Forward display callbacks/s | 120.0 / 120.0 | 111.0 / 114.0 |
| Backward display callbacks/s | 120.0 / 120.0 | 118.5 / 115.5 |
| Forward callback p95, ms | 8.47 / 8.44 | 14.97 / 14.96 |
| Backward callback p95, ms | 8.47 / 8.45 | 11.34 / 11.37 |
| Forward app CPU, % of 1 core | 92.4 / 87.7 | 140.7 / 143.0 |
| Backward app CPU, % of 1 core | 77.6 / 73.0 | 132.4 / 134.9 |
| Peak memory, MB | 81.1 / 82.0 | 98.1 / 87.4 |
| Memory after 5 s rest, MB | 43.6 / 41.3 | 39.6 / 39.0 |

### Crypto 5k launch

The 5,000-coin Markets fixture on the same physical 11-inch iPad Pro (iPadOS 26.7.3, 120 Hz), from process creation to the first frame showing both chart endpoints across both run orders. Four-arm matched run on 2026-12-03 (One `f0acede6bc94`, unbaked; Exact, UIKit, and React Native from reference source `aaab511afde3`):

| Crypto 5k on iPad Pro | One | UIKit | Exact | React Native |
| --- | ---: | ---: | ---: | ---: |
| Fresh launch, ms | 214.53 | 243.10 | 482.27 | 985.19 |
| Warm relaunch, ms | 149.72 | 214.91 | 508.07 | 651.12 |
| Fresh memory, MB | 46.45 | 29.38 | 36.51 | 74.44 |
| Warm memory, MB | 47.10 | 29.43 | 36.05 | 73.07 |

A two-arm verification on 2026-12-04 (`94ba9f78d71b`) measured One `241.0 / 225.0 ms` fresh (`152.0 / 156.0 ms` warm) against Exact `581.0 / 564.0 ms` fresh (`460.0 / 461.0 ms` warm).

### 10,000-message chat

The public [rn-vs-exact-chat](https://github.com/magrinj/rn-vs-exact-chat) French conversation, unchanged data, on the physical 11-inch iPad Pro (iPadOS 26.7.3, 120 Hz). Three-arm 64-gesture scroll replay on 2026-12-03 (One `86a39bc93430`, Exact `42d63ec2d3c9`, React Native `548ce9c77fe6`, two interleaved repetitions):

| App | Scroll callback p95 / p99, ms | Late callbacks | App CPU, % of 1 core |
| --- | ---: | ---: | ---: |
| One | 26.4 / 46.5 and 33.3 / 51.0 | 90 / 93 | 61.4 / 58.2 |
| React Native | 65.4 / 211.4 and 59.4 / 191.3 | 126 / 123 | 116.5 / 109.6 |
| Exact | 138.2 / 214.8 and 122.4 / 297.8 | 103 / 88 | 89.8 / 84.0 |

A Dec 4–6 two-arm refresh measured One ready after install at `253.4 / 228.3 ms` (`169.2 / 158.1 ms` relaunch) vs Exact `329.6 / 272.5 ms` (`217.0 / 220.1 ms` relaunch), and 64-gesture scroll p95/p99 at `34.2 / 97.1` and `36.1 / 74.6 ms` (`63.0 / 66.1%` CPU) vs Exact `142.0 / 357.9` and `113.8 / 200.3 ms` (`86.9 / 84.9%` CPU).

### ShopBench storefront (4 frameworks)

The unmodified [Everbloom storefront](https://github.com/whiskerrs/benchmarks) measured 2026-12-06 across four frameworks with zero replay misses: One `6f54404384f7`, Exact `d7b687121843`, Native Shell `0.4.0`, and NitroUI `0.3.0`. Cold launch ran both on the physical 11-inch iPad Pro  and on an idle iPhone 17 Pro simulator (Darwin `p_starttime`, 5 launches × 2 orders, caches cleared). The full `testJourney` (Home, collections, 5 product pages, search, and return to Home) ran on an idle iPhone 17 Pro simulator (`air-24`).

| Measurement | One | Exact | Native Shell | NitroUI |
| --- | ---: | ---: | ---: | ---: |
| Physical iPad Pro L1 first frame, ms | 219.1 | 443.5 | 101.9 | 238.4 |
| Physical iPad Pro L2 loaded Home, ms | 335.9 | 666.4 | 176.5 | 513.2 |
| Simulator cold launch to Home (fwd / rev), ms | 877.5 / 877.1 | 1,056.1 / 1,034.0 | 859.2 / 851.7 | 844.5 / 833.4* |
| Simulator Home footprint 5 s after load, MB | 37.36 | 33.15 | 74.06 | 78.15 |
| Full journey total CPU (C1), s | 46.34 | 48.14 | 46.09 | 55.32 |
| Full journey 5 product visits CPU, s | 7.76 | 8.06 | 9.41 | 11.07 |
| Full journey collection cycle 2 scroll CPU, s | 8.51 | 9.09 | 8.00 | 9.59 |
| Full journey search scroll CPU, s | 6.29 | 7.10 | 5.99 | 8.18 |
| Full journey loaded Home footprint (M1), MB | 40.64 | 36.95 | 77.96 | 81.35 |
| Full journey peak footprint (M2), MB | 74.42 | 57.15 | 295.52 | 453.33 |
| Full journey final Home footprint (M3), MB | 71.85 | 55.15 | 286.98 | 422.81 |

`*` On simulator cold Home load, NitroUI fetched 15 replay requests versus 24 for One, Exact, and Native Shell. Full journey replay totals were 210 (One), 211 (Exact), 233 (NSH), and 204 (NitroUI), all with zero misses.

### iOS release download

Arm64 Release builds on 2026-12-04. Xcode 27.1 thinned each build for iPhone Air, and the same ZIP compression settings were used to estimate App Store download size. One `6f206af8c93c`, React Native 0.88.1 with Hermes.

| App | Estimated download, MB |
| --- | ---: |
| One, lean fixture | 32.40 |
| One, Everbloom storefront | 31.76 |
| React Native, Everbloom storefront | 6.23 |

## Desktop (macOS and Linux)

### macOS Markdown launch and 60 Hz scroll

Measured 2026-12-06 on macOS arm64 (60 Hz ScreenCaptureKit capture) comparing One (native AppKit host) against native AppKit (`NSTextView`) and Exact on the same 45 KB (`readme.md`) and 2.4 MB (`corpus.md`) documents.

| Metric | One | Native AppKit | Exact |
| --- | ---: | ---: | ---: |
| Warm launch to content (`readme.md` 45 KB), ms | 178.4 | 182.1 | 373.0* |
| Warm launch to content (`corpus.md` 2.4 MB), ms | 252.4 | 1,301.9 | 441.8* |
| Scroll `p-paragraph-1m` (3,600 pt/s), fps | 52.2 | 59.9 | 52.4 |
| Trackpad scroll `corpus.md` (3,600 pt/s), fps | 47.8 | 58.8 | 50.1 |
| Fast fling `corpus.md` (12,000 pt/s), fps | 45.1 | 57.2 | 54.1 |
| Scroll `p-dense-inline-1m` (3,600 pt/s), fps | 41.3 | 59.1 | 56.7 |

`*` Exact's built-in Rust Markdown reader (`exact/apps/markdown`) also renders a left file-list sidebar and parses off-thread (~100 ms blank window before content); One uses its built-in C++ `NativeMarkdown` view and paints on the first frame; AppKit uses Foundation's built-in synchronous `AttributedString(markdown: .full)` parser into `NSTextView`.

### 500-row Quote Table (macOS and Linux)

Live 500-row financial quote table measured against Native Shell (`nsh`). macOS ran 2026-12-04 on MacBook Air (One `1f276174dfe6`); Linux ran 2026-12-06 on Ubuntu 26.04 / GTK 4.22.4 / Weston 14.0.2 headless 60 Hz (4 CPUs, One `ef4a46610923`, forward / reverse).

| Platform and rate (% of 1 core) | One | Native Shell |
| --- | ---: | ---: |
| macOS idle CPU | 0.20% | 0.83% |
| macOS 200 updates/s CPU | 31.62% | 85.96% |
| macOS 1,000 updates/s CPU | 32.15% | 84.82% |
| Linux idle CPU (fwd / rev) | 0.61% / 0.53% (0.57%) | 3.03% / 6.81% (4.92%) |
| Linux 200 updates/s CPU (fwd / rev) | 216.2% / 277.1% | 199.3% / 185.8% |
| Linux 1,000 updates/s CPU (fwd / rev) | 206.1% / 263.7% | 225.6% / 214.0% |

## Native Android

### `xplat-benchmarks` Size L (physical 90 Hz device)

Measured 2026-12-06 on a physical Motorola moto g stylus 2022 (`arm64-v8a`, MediaTek Helio G88, Android 12 API 31, 90 Hz display, thermal status 0) attached to a quiet host. One `f0eab767a4da` (with review follow-up `85f478b6506a`) against Android Views (API 31, RecyclerView 1.4.0, Flexbox 3.0.0), Jetpack Compose (BOM 2026.09.00), Native Shell `0.4.0`, Lynx `4.1.0`, and React Native `0.87.1` (Fabric + Hermes + FlashList v2). Values are forward / reverse medians in milliseconds (lower is better).

| Scenario (Size L, ms) | One | Android Views | Jetpack Compose | Native Shell | Lynx | React Native |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `grid-dashboard` mount | 215.1 / 212.2 | 333.8 / 334.6 | 485.3 / 486.6 | 902.1 / 900.3 | 921.0 / 921.0 | 2,080 / 2,170 |
| `relayout-style` mount | 195.5 / 194.6 | 444.8 / 445.9 | 223.0 / 221.0 | 535.2 / 535.3 | 750.0 / 768.0 | 3,544 / 3,512 |
| `relayout-style` restyle | 110.7 / 110.8 | 253.6 / 260.1 | 129.7 / 131.8 | 275.4 / 266.7 | 316.0 / 333.0 | 3,090 / 2,970 |
| `relayout-style` restore | 122.0 / 112.0 | 250.9 / 253.8 | 124.6 / 125.5 | 216.5 / 216.5 | 285.0 / 364.0 | 408.8 / 444.8 |
| `insert-remove` mount | 699.3 / 699.7 | 2,047 / 2,028 | 1,217 / 1,231 | 2,183 / 2,323 | 2,747 / 2,797 | 27,543 / 29,707 |
| `insert-remove` insert | 189.5 / 187.7 | 193.8 / 191.6 | 386.6 / 411.4 | 171.9 / 170.2 | 399.0 / 399.0 | 1,614 / 28,308 |
| `insert-remove` remove | 116.0 / 115.9 | 43.1 / 43.1 | 2,608 / 2,604 | 84.7 / 84.1 | 950.0 / 982.0 | 22,721 / 24,415 |
| `text-flow` mount* | 416.2 / 416.3 | 275.7 / 272.8 | 377.1 / 381.4 | 729.9 / 725.9 | 550.0 / 534.0 | 505.1 / 506.2 |
| `list-scroll` mount (5,000 rows) | 75.0 / 82.1 | 24.6 / 30.7 | 57.9 / 55.5 | 78.2 / 99.6 | 3,164 / 3,113 | 96.9 / 118.4 |

`*` In `text-flow`, Views, Compose, and React Native explicitly force `BREAK_STRATEGY_SIMPLE`, while One preserves Android `TextView`'s default `BREAK_STRATEGY_HIGH_QUALITY` across all 600 multi-line paragraphs.

### 5,000-row scroll and cold start (physical 90 Hz Android)

Alternating two-order 90 Hz scroll runs (`11.11 ms` vsync) on the same Moto G Stylus 2022 (Lynx exceeded the 3 s mount timeout). Cold start ran 20 alternating `am start -W` rounds after `speed-profile` compilation (Exact renders its `cold-start` feed; One renders the `xplat-benchmarks` home screen).

| App | 5k scroll display p95 (R1 / R2) | 5k scroll HWUI p95 (R1 / R2) | Janky frames | Cold start median (`am start -W`) |
| --- | ---: | ---: | ---: | ---: |
| Android Views | 11.20 / 11.18 ms | 14 / 14 ms | 0.0% | — |
| Native Shell 0.4.0 | 11.28 / 11.19 ms | 17 / 14 ms | 0.4% | — |
| React Native 0.87.1 | 11.92 / 11.36 ms | 24 / 22 ms | 2.1% | — |
| One (`f0eab767a4da`) | 22.39 / 22.36 ms | 31 / 32 ms | 24.7% | 433.0 ms |
| Jetpack Compose | 22.26 / 22.26 ms | 44 / 40 ms | 29.8% | — |
| Exact (`5ce30a60`) | — | — | — | 341.5 ms |

## Web scoreboard

### SignalDesk 3-route equal-work app (4 frameworks)

Measured 2026-12-06 on a quiet MacBook Air M1 (macOS 27.2.0, Node 24.22.3, Chromium 156). One `2ad12cc416f2`, TanStack Start `1.169.7`, Exact `f9f67ad58237` (static `render=build`), and Next.js `16.5.0` (App Router + Turbopack). NitroUI has no web target; Native Shell `0.8.0` ships a 5.7 MB client-only WASM+QuickJS bundle with no SSR.

| Median metric | One | TanStack Start | Exact (static) | Next.js 16.5 |
| --- | ---: | ---: | ---: | ---: |
| Production build | 0.695 s | 1.138 s | 2.439 s | 2.768 s |
| Dev server first response | 1.022 s | 0.839 s | 1.826 s | 1.177 s |
| Cold dev start to visible | 1.407 s | 0.948 s | 2.088 s | 1.334 s |
| Warm HMR edit to screen | 48.8 ms (5/5 kept) | 98.8 ms (5/5 kept) | 2,445.6 ms (reload) | 48.4 ms (5/5 kept) |
| First byte (TTFB) | 1.00 ms | 1.30 ms | 0.40 ms | 2.50 ms |
| Content shown | 32.0 ms | 36.0 ms | 32.0 ms | 36.0 ms |
| First React commit | 58.45 ms | 40.55 ms | — | 50.30 ms |
| First interactive (toggle) | 73.20 ms | 58.10 ms | 57.10 ms | 58.20 ms |
| JS transferred on `/` (gzip) | 88.6 KB | 91.2 KB | 0 KB* | 147.3 KB |
| CSS transferred on `/` (gzip) | 1.6 KB | 1.5 KB | 6.0 KB | 1.7 KB |
| Production server memory (RSS) | 83.6 MiB | 77.2 MiB | 78.3 MiB | 147.3 MiB |

`*` Exact defers 87.9 KB gzip JS until first click and triggers a full page reload on edit (0/5 React state retained).

### One docs site and Team Machine

On the One docs introduction page, One swept all 12 of 12 medians against TanStack Start `1.169.7` on a single build (2026-12-04, One `b0008a6137a2`, Node 24, headless Chromium):

| Median metric (One Docs) | One | TanStack Start |
| --- | ---: | ---: |
| Production build | 28.15 s | 45.67 s |
| Warm HMR edit to screen | 283 ms | 1,441 ms |
| First byte (TTFB) | 1.65 ms | 1.70 ms |
| Heading shown | 38.25 ms | 44.50 ms |
| First React commit | 102.4 ms | 104.1 ms |
| JS transferred per route | 230.8 KB | 272.0 KB |
| Production server memory | 85.0 MiB | 244.4 MiB |

On the populated Chats route of a production app, One had the best median in every row against TanStack Start (2026-11-21, One `3bf8f8c8312d`, Node 24.22.3):

| Median metric (Team Machine Chats) | One | TanStack Start |
| --- | ---: | ---: |
| Production build | 6.87 s | 8.43 s |
| Dev server first response | 1.60 s | 6.89 s |
| Dev edit to screen | 60.2 ms | 342.9 ms |
| Cold dev start to visible content | 8.06 s | 16.88 s |
| First byte (TTFB) | 6.50 ms | 8.90 ms |
| First React commit | 107.45 ms | 115.90 ms |
| JS transferred per route | 667.1 KB | 753.4 KB |
| Production server memory | 76.5 MiB | 99.7 MiB |

## Hot reload (edit to screen)

Measured from atomic file save to the first captured frame showing the updated pixels while retaining React state (component JSX/text edits and inline style edits, 10 saves per row after warm-up). Exact's published web reference is 99 ms.

| Target and fixture | Device | One build | Date | Component edit, median ms | Style edit, median ms |
| --- | --- | --- | --- | ---: | ---: |
| Web starter | Linux host, headless Chromium 156, Bun 1.4.4 | `2d5866533611` | 2026-12-02 | 21.9 | 26.0 |
| Web populated Chats | Linux host, headless Chromium 156, Bun 1.4.4 | `2d5866533611` | 2026-12-02 | 24.8 | 32.1 |
| iOS populated Chats | iPhone 17 Pro simulator, iOS 27.0 | `f2bd295bcea4` | 2026-12-02 | 57.8 | 69.2 |

## Browser parity

### CSS WPT app suite

224 selected Web Platform Tests app CSS cases (214 static references and 10 motion checks), rendered natively by One's C++ and Skia core and by Chromium 156.0.8078.4 at WPT `5efa683252a6a`, at 800 × 600 CSS px.

| Run | One (native) | Chromium 156 |
| --- | ---: | ---: |
| 2026-12-06, One `ef4a46610923` | **203 / 224 (90.6%)** | 200 / 224 (89.3%) |
| 2026-12-03, One `5c5d65563ecc` | 196 / 224 (87.5%) | 200 / 224 (89.3%) |

### MotionMark

How close is One's iOS renderer to a real browser? On iOS, One draws HTML and CSS with native views, never a WebView. MotionMark 1.3 stresses a browser by animating thousands of elements, CSS effects, and SVGs at once. We ran all 14 DOM, HTML, and composite stages (`5d9c88136d59`) in One and in Safari's WKWebView on the same iPhone 17 Pro simulator (iOS 27.0, 402 × 874 pt at 3×, 9 s 60 Hz callback ramps in both One → WKWebView and WKWebView → One orders, 56/56 qualified arms) at One `40905ff44c9e` (`06df19e6a7f1`), 2026-12-06. Scores are One's speed as a percentage of WKWebView, so 100% is parity; One beats WKWebView on 12 of 14 stages.

| Stage | Forward (One → WK) | Reverse (WK → One) | Combined vs WKWebView |
| --- | ---: | ---: | ---: |
| DOM particles, SVG masks (`particles`) | 2,376.83% | 3,080.92% | 2,706.07% |
| CSS bouncing SVG images (`css-images`) | 1,328.44% | 1,246.66% | 1,286.90% |
| Focus (`focus`) | 622.93% | 566.54% | 594.07% |
| Bouncing gradients (`gradients`) | 326.89% | 211.88% | 263.18% |
| Bouncing clipped rects (`clipped`) | 246.79% | 267.52% | 256.94% |
| Transforms (`transforms`) | 201.89% | 189.37% | 195.53% |
| Bouncing filter circles (`filters`) | 161.50% | 155.36% | 158.40% |
| Bouncing blend circles (`blends`) | 144.51% | 145.74% | 145.12% |
| Bouncing tagged images (`tagged-images`) | 132.19% | 140.94% | 136.49% |
| Bouncing CSS circles (`circles`) | 86.06% | 179.60% | 124.32% |
| Multiply (`multiply`) | 110.25% | 133.77% | 121.44% |
| Compositing (`composite`) | 123.71% | 115.18% | 119.37% |
| Design (`design`) | 52.57% | 46.29% | 49.33% |
| Leaves (`leaves`) | 43.86% | 48.50% | 46.12% |
| **Geometric mean of all 14 stages** | **207.12%** | **215.41%** | **211.22%** |

## Coding-agent benchmarks

### Cross-platform full app (Fieldbook: Web + iOS from one codebase)

Unattended `claude-sonnet-4-6` agents (70-turn cap) build the same Fieldbook catalog, search, filter, detail, and create-entry modal app from one codebase targeting both web and native iOS Simulator. One run per arm, 2026-11-22, harness `6740fa70c232`:

| Arm | Wall (min) | Turns | Tokens (M) | Cost ($) | LOC | Shared % | Web Checks | iOS Sim | Web TTFB | iOS Launch | iOS Mem |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- | ---: | ---: | ---: |
| One | 38.5 | 71 | 5.48 | $2.63 | 1,121 | 95.7% | 6/6 (4/4 audits) | PASS | 3 ms | 5,854 ms | 341.7 MB |
| Exact | 101.4 | 71 | 6.43 | $3.12 | 393 | 100% | 6/6 | PASS | 2 ms | 4,253 ms | 312.9 MB |
| Native Shell (0.6.1) | 15.8 | 49 | 1.98 | $2.81 | 16,944 | 100% | 1/6 | PASS | — | 9,465 ms | 318.8 MB |

### Web-only Pokédex app (Nolan Lawson harness)

Unattended `claude-sonnet-4-6` agents build the full Pokédex web app against Nolan Lawson's 54-test Playwright acceptance suite. Time is the agent's whole build session, not the suite's run time. Run 2026-11-22, harness `6740fa70c232`. The turn caps differed: One R2 ran under the harness default cap of 90 and used 93 turns, while the R1 arms used 81, so the time, token, and cost comparisons below are not at equal turn budgets:

| Framework | Acceptance Tests | Tokens (M) | Cost ($) | Time (min) | Turns | LOC |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| One (R2, updated docs) | 53 / 54 (98.1%) | 5.53 | $10.53 | 79.8 | 93 | 1,300 |
| One (R1) | 50 / 54 (92.6%) | 6.88 | $8.84 | 97.8 | 81 | 1,404 |
| Exact (R1) | 54 / 54 (100%) | 8.12 | $14.67 | 160.9 | 81 | 39,608* |
| TanStack Start (R1) | 0 / 54 (build fail) | 8.00 | $4.73 | 32.8 | 81 | 2,321 |

Improving the bundled One docs between R1 and R2 cut agent framework-source reads from 28 to 2, reduced total tokens by 19.6% (32% fewer tokens than Exact and 31% fewer than TanStack Start), cut wall-clock time by 18.4% (2.0x faster than Exact), and raised test pass rate from 50/54 to 53/54. (`*` Exact LOC includes generated/vendored files under `app/`.)
