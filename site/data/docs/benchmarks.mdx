---
title: "Benchmarks"
description: "Cross-platform benchmarks for One across desktop GUI frameworks, native iOS, Android, Web, browser parity, and coding agents."
---

Matched release runs on the same apps and machines, comparing One against GPUI, Rune, Iced, zgui, UIKit, AppKit, Android Views, Jetpack Compose, Exact, React Native, Native Shell, NitroUI, Lynx, Next.js, and TanStack Start. Every table names the hardware, builds, and UTC run date. All native iOS runs are unbaked signed Release builds with no pre-baked startup plans.

## Summary

<DenseBenchmarkShowcase showFooterLink={false} />

Agent times measure a coding agent's full session building the app. See [Coding agents](#coding-agents).

## Desktop GUI (macOS)

### Dashboard and 1M-row virtual list (5 frameworks)

Measured 2026-12-20 on an Apple M2 MacBook Air (60 Hz Metal) using the [zortax/gui-bench](https://github.com/zortax/gui-bench) workload: an interactive analytics dashboard at 30 and 3,000 rows (39,267 nodes at 3,000 rows) plus a 1,000,000-row virtualized list. Latency is input-to-verified-pixel p50 (ms); memory is end physical footprint (MB); scroll is sustained fps and CPU %. Lower is better except fps.

| Workload and metric | One | Iced | zgui | Rune | GPUI |
| --- | ---: | ---: | ---: | ---: | ---: |
| 30-row nav hover, ms | **15.3** | 16.9 | 21.0 | 21.7 | 72.0 |
| 30-row table hover, ms | **15.2** | 16.4 | 21.9 | 36.6 | 70.1 |
| 30-row chart toggle, ms | **25.0** | 35.2 | 40.6 | 34.5 | 76.0 |
| 30-row menu open, ms | **26.8** | 37.8 | 51.0 | 59.5 | 66.8 |
| 30-row live tick CPU, % | **2.7%** | 10.5% | 10.5% | 7.1% | 17.5% |
| 30-row end memory, MB | **46.7** | 163.6 | 309.4 | 97.2 | 112.3 |
| 3,000-row nav hover, ms | **17.4** | 34.9 | 23.1 | 21.4 | 124.1 |
| 3,000-row chart toggle, ms | **32.5** | 38.8 | 69.6 | 48.0 | 158.8 |
| 3,000-row menu open, ms | **50.0** | 72.1 | 58.5 | 68.2 | 160.9 |
| 3,000-row sort, ms | 90.5 | 96.3 | 61.5 | **14.1** | 158.3 |
| 1M-row scroll (60 Hz) | **58.5 fps / 9.7%** | 59.3 fps / 13.4% | 59.9 fps / 32.4% | 0.7 fps* | 58.5 fps / 10.8% |
| 1M-row end memory, MB | 130.3 | **77.5** | 156.5 | 197.1 | 126.3 |

`*` Rune stalled at 0.7 fps (8.8% CPU) during the 1M-row virtual list scroll on macOS Metal.

### macOS Markdown and Quote Table

Markdown launch measured 2026-12-06 on macOS arm64 (60 Hz ScreenCaptureKit) on 45 KB and 2.4 MB documents. The 500-row live quote table ran against Native Shell on macOS (2026-12-04) and Linux GTK 4 / Weston 60 Hz (2026-12-06).

| Metric | One | Native AppKit | Exact | Native Shell |
| --- | ---: | ---: | ---: | ---: |
| Markdown warm launch (45 KB), ms | **178.4** | 182.1 | 373.0* | — |
| Markdown warm launch (2.4 MB), ms | **252.4** | 1,301.9 | 441.8* | — |
| macOS 500-row quotes 200/s CPU | **31.6%** | — | — | 86.0% |
| macOS 500-row quotes 1,000/s CPU | **32.2%** | — | — | 84.8% |
| Linux 500-row quotes idle CPU | **0.57%** | — | — | 4.92% |

`*` Exact's Rust Markdown reader renders a sidebar and parses off-thread (~100 ms blank window). One uses its C++ `NativeMarkdown` view and paints on Frame 1.

## Native iOS

Measured on a physical 11-inch iPad Pro (`iPad8,1`, iPadOS 26.7.3, 120 Hz) across forward and reverse run orders (2026-12-03 to 2026-12-06), unbaked Release builds, visually verified on Frame 1.

### Heavy list, Crypto 5k, and 10k chat

| Workload and metric | One | UIKit | Exact | React Native |
| --- | ---: | ---: | ---: | ---: |
| Heavy list fresh launch, ms | **390.1** | 563.2 | 516.5 | 1,682.4 |
| Heavy list warm relaunch, ms | **360.5** | 645.4 | 513.6 | 1,437.2 |
| Heavy list 1st-frame memory, MB | **44.2** | 51.0 | 44.4 | 148.7 |
| 120 Hz fling fps (fwd / rev) | **120.0 / 120.0** | — | 111.0 / 114.0 | — |
| 120 Hz fling callback p95, ms | **8.46** | — | 14.97 | — |
| 120 Hz fling scroll CPU (1 core) | **82.7%** | — | 137.8% | — |
| Crypto 5k fresh launch, ms | **214.5** | 243.1 | 482.3 | 985.2 |
| Crypto 5k warm relaunch, ms | **149.7** | 214.9 | 508.1 | 651.1 |
| Crypto 5k fresh memory, MB | 46.5 | **29.4** | 36.5 | 74.4 |
| 10k chat scroll p95, ms | **29.9** | — | 130.3 | 62.4 |
| 10k chat scroll CPU (1 core) | **59.8%** | — | 86.9% | 113.1% |

### ShopBench storefront (4 frameworks)

The unmodified [Everbloom storefront](https://github.com/whiskerrs/benchmarks) measured 2026-12-06 with zero replay misses: One `6f54404384f7`, Exact `d7b687121843`, Native Shell `0.4.0`, and NitroUI `0.3.0`. Cold launch ran on the physical 11-inch iPad Pro; full `testJourney` ran on an idle iPhone 17 Pro simulator.

| Measurement | One | Exact | Native Shell | NitroUI |
| --- | ---: | ---: | ---: | ---: |
| iPad Pro L1 first frame, ms | 219.1 | 443.5 | **101.9** | 238.4 |
| iPad Pro L2 loaded Home, ms | 335.9 | 666.4 | **176.5** | 513.2 |
| Full journey total CPU, s | 46.34 | 48.14 | **46.09** | 55.32 |
| Full journey loaded Home RAM, MB | 40.64 | **36.95** | 77.96 | 81.35 |
| Full journey peak RAM, MB | 74.42 | **57.15** | 295.52 | 453.33 |
| Full journey final Home RAM, MB | 71.85 | **55.15** | 286.98 | 422.81 |

Estimated App Store download size (arm64 Release thinned for iPhone Air, 2026-12-04): One Everbloom storefront **31.8 MB** (lean fixture 32.4 MB) vs React Native 0.88.1 **6.2 MB**.

## Native Android

Measured 2026-12-06 on a physical Motorola moto g stylus 2022 (`arm64-v8a`, Android 12, 90 Hz) on `xplat-benchmarks` Size L. Values are medians across forward and reverse run orders in milliseconds (lower is better).

| Scenario (Size L, ms) | One | Android Views | Jetpack Compose | Native Shell | Lynx | React Native |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `grid-dashboard` mount | **213.7** | 334.2 | 486.0 | 901.2 | 921.0 | 2,125 |
| `relayout-style` mount | **195.1** | 445.4 | 222.0 | 535.3 | 759.0 | 3,528 |
| `relayout-style` restyle | **110.8** | 256.9 | 130.8 | 271.1 | 324.5 | 3,030 |
| `insert-remove` mount | **699.5** | 2,038 | 1,224 | 2,253 | 2,772 | 28,625 |
| `insert-remove` insert | 188.6 | 192.7 | 399.0 | **171.1** | 399.0 | 14,961 |
| `insert-remove` remove | 116.0 | **43.1** | 2,606 | 84.4 | 966.0 | 23,568 |
| `list-scroll` mount (5k rows) | 78.6 | **27.7** | 56.7 | 88.9 | 3,139 | 107.7 |
| 5k scroll HWUI p95 (90 Hz) | 31.5 | **14.0** | 42.0 | 15.5 | — | 23.0 |

## Web and hot reload

### SignalDesk 3-route app (4 frameworks)

Measured 2026-12-06 on an Apple M1 MacBook Air (Node 24.22.3, Chromium 156): One `2ad12cc416f2`, TanStack Start `1.169.7`, Exact `f9f67ad58237` (static), and Next.js `16.5.0` (App Router + Turbopack).

| Median metric | One | TanStack Start | Exact (static) | Next.js 16.5 |
| --- | ---: | ---: | ---: | ---: |
| Production build | **0.70 s** | 1.14 s | 2.44 s | 2.77 s |
| Warm HMR edit to screen | 48.8 ms (kept) | 98.8 ms (kept) | 2,446 ms (reload) | **48.4 ms** (kept) |
| First byte (TTFB) | 1.00 ms | 1.30 ms | **0.40 ms** | 2.50 ms |
| Content shown | **32.0 ms** | 36.0 ms | **32.0 ms** | 36.0 ms |
| JS transferred on `/` (gzip) | **88.6 KB** | 91.2 KB | 0 KB* | 147.3 KB |
| Production server memory (RSS) | 83.6 MiB | **77.2 MiB** | 78.3 MiB | 147.3 MiB |

`*` Exact defers 87.9 KB gzip JS until first click and triggers a full page reload on edit.

### Larger sites and warm hot reload

On the One docs site (2026-12-04, Node 24) and the Team Machine Chats route (2026-11-21), One swept every median against TanStack Start `1.169.7`: docs build **28.2 s** vs 45.7 s, docs HMR **283 ms** vs 1,441 ms, docs server RAM **85 MiB** vs 244 MiB, Chats HMR **60.2 ms** vs 342.9 ms.

Warm edit-to-screen hot reload with React state retained (2026-12-02, 10 saves after warm-up; Exact published web reference is 99 ms): web starter **21.9 ms** component / 26.0 ms style, web Chats **24.8 ms** / 32.1 ms, iOS Simulator Chats **57.8 ms** / 69.2 ms.

## Browser parity

One renders HTML and CSS with native views and its C++ and Skia layout core, never a WebView.

| Suite (2026-12-06) | One (native) | Browser baseline |
| --- | ---: | ---: |
| CSS WPT app suite (224 cases, 800 × 600) | **203 / 224 (90.6%)** | Chromium 156: 200 / 224 (89.3%) |
| MotionMark 1.3 (14 stages, iOS 60 Hz mean) | **211.2%** | Safari WKWebView: 100.0% |
| MotionMark stages above WKWebView parity | **12 of 14** | Top stages: SVG masks 2,706%, SVG images 1,287%, Focus 594% |

## Coding agents

Unattended `claude-sonnet-4-6` agents building complete apps from scratch (2026-11-22, harness `6740fa70c232`). Times measure the agent's full build session.

| Benchmark and arm | Result | Wall time | Tokens | Cost | LOC |
| --- | ---: | ---: | ---: | ---: | ---: |
| Fieldbook (Web + iOS), One | **6/6 web, iOS pass** | **38.5 min** | **5.48M** | **$2.63** | 1,121 (95.7% shared) |
| Fieldbook (Web + iOS), Exact | 6/6 web, iOS pass | 101.4 min | 6.43M | $3.12 | 393 |
| Fieldbook (Web + iOS), Native Shell | 1/6 web, iOS pass | 15.8 min | 1.98M | $2.81 | 16,944 |
| Pokédex (54 web tests), One (R2*) | **53 / 54 (98.1%)** | **79.8 min** | **5.53M** | **$10.53** | 1,300 |
| Pokédex (54 web tests), Exact (R1) | 54 / 54 (100%) | 160.9 min | 8.12M | $14.67 | 39,608 |
| Pokédex (54 web tests), TanStack (R1) | 0 / 54 (build fail) | 32.8 min | 8.00M | $4.73 | 2,321 |

`*` One R2 used updated bundled docs (93 turns vs 81 turns for R1 arms), cutting framework-source reads from 28 to 2 and total tokens by 19.6% vs One R1 (50/54, 6.88M tokens, 97.8 min).
