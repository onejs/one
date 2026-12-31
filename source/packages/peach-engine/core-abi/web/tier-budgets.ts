// brotli (quality 11) byte budgets for the light web's tiers (specs/peach/light-web.md).
// each is the last measured size plus the headroom where a real regression starts:
// 10% for JS and small kernels, 5% for the light wasm, 2% for the multi-megabyte
// closure wasm. a failure means something large was linked or bundled; find it.
// lower a budget when a cut lands, and raise one only for a feature that needs the
// bytes, naming it in the commit. scripts/check/peach-light-web-size.ts checks the
// JS; the closure build checks the wasm when it links.

// each tier's JS, bundled from packages/peach-engine/core-abi/web
export const LIGHT_WEB_JS = [
  {
    name: 'tier 1 DOM core and client',
    entry: `export { createDomCore } from './dom-core'; export * from '@one/runtime/web/client'`,
    // 22,092 measured
    brotli: 24_300,
  },
  {
    name: 'tier 2 light core and client',
    entry: `export { createLightCore } from './light-core'; export * from '@one/runtime/web/client'`,
    // 14,837 measured
    brotli: 16_300,
  },
  {
    name: 'tier 3 wasm host and client',
    entry: `export { createWasmCore } from '../../../one-runtime/src/web/standalone-wasm-link'; export { closurePainter } from '@one/runtime/web/wasm-core'; export * from '@one/runtime/web/client'`,
    // 11,138 measured
    brotli: 12_250,
  },
  {
    name: 'tier 3 GPU host and client',
    entry: `export { createGpuCore } from '../gpu/web/host'; export * from '@one/runtime/web/client'`,
    // 12,293 measured
    brotli: 13_500,
  },
]

// tier 1's native gesture and nested-scroll kernels, 30,565 measured; no renderer or Skia
export const TIER1_GESTURES_BROTLI = 33_600
// the game template's world.wasm, 67,820 measured on a mac and about 200 more on linux; optional
// kernels load on demand
export const WORLD_WASM_BROTLI = 68_300

// the closure core's abi wasm with Skia, 2,927,569 measured; 197 KB of it is the png
// and jpeg decoders box.cpp reaches through SkCodec (closure/build.ts)
export const TIER3_WASM_BROTLI = 2_986_000

// stage delegates jpeg, webp, gif, and text editing chrome to the browser.
export const STAGE_WASM_BROTLI = 2_750_000

// the Skia-free core's light wasm, 162,032 measured. the browser shapes its text, so
// it links no attributed text record; unreachable arena kinds, swiftui, inline layout
// and tracing stay out through the closure's build flags.
export const TIER2_WASM_BROTLI = 170_000

// dawn's browser bindings plus the nested-scroll host import, 13,035 measured
export const TIER3_GPU_GLUE_BROTLI = 14_300
