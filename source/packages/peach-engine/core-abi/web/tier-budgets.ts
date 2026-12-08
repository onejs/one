// brotli (quality 11) byte budgets for the light web's tiers
// (specs/peach/light-web.md), a few percent over the measured bytes. raise one
// only when the tier truly needs it, in the commit that grows it, and say why.
// scripts/check/peach-light-web-size.ts checks the JS; the closure build checks
// the wasm when it links.

// each tier's JS, bundled from packages/peach-engine/core-abi/web
export const LIGHT_WEB_JS = [
  {
    name: 'tier 1 DOM core and client',
    entry: `export { createDomCore } from './dom-core'; export * from '@one/runtime/web/client'`,
    // 21,251 measured with the shared role, state and relationship record projected to aria
    // the integrated observer demand and packed markdown style records measure 21,745.
    // the Peach adoption ff5dad3ea8ae (press focus origins, per-surface pointer type, DOMMatrix) measures 21,814.
    // the preserve-breaks and break-spaces nowrap enum values measure 21,915, covered by the increase in ecf381361ae0.
    // d49262aa2241 (CSS cursor 36-value enum + EventType.contextMenu) measures 22,015.
    brotli: 22_150,
  },
  {
    name: 'tier 2 light core and client',
    entry: `export { createLightCore } from './light-core'; export * from '@one/runtime/web/client'`,
    // 14,111 measured with the linker shared by standalone wasm and engine scenes; +63 from list motion row masks (14,433 measured); 14,515 with the Peach adoption ff5dad3ea8ae
    // d49262aa2241 (CSS cursor enum + EventType.contextMenu) measures 14,750.
    brotli: 14_850,
  },
  {
    name: 'tier 3 wasm host and client',
    entry: `export { createWasmCore } from '../../../one-runtime/src/web/standalone-wasm-link'; export { closurePainter } from '@one/runtime/web/wasm-core'; export * from '@one/runtime/web/client'`,
    // 10,304 measured with the shared core linker; +62 brotli from d200f48ef94d scroll-refresh record/client (10,585 measured); +102 from list motion row masks (10,716 measured)
    // integrated hosts measured up to 10,755 brotli bytes; 10,806 with the Peach adoption ff5dad3ea8ae; 10,896 with deferred Wasm pre-instantiate 84e2a291 and white-space break-spaces 9fe63f81.
    // d49262aa2241 (CSS cursor enum + EventType.contextMenu) measures 11,074.
    brotli: 11_150,
  },
  {
    name: 'tier 3 GPU host and client',
    entry: `export { createGpuCore } from '../gpu/web/host'; export * from '@one/runtime/web/client'`,
    // 11,374 measured with the shared core linker and layer transaction hand-off; +41 brotli from d200f48ef94d scroll-refresh and +328 from eac49862c41c direct GPU host (11,974 measured)
    // integrated hosts measured up to 12,092 brotli bytes; 12,187 with the Peach adoption ff5dad3ea8ae.
    // d49262aa2241 (CSS cursor enum + EventType.contextMenu) measures 12,215.
    brotli: 12_300,
  },
]

// tier 1's shared native gesture and nested-scroll kernels, 29,075 measured on the cut merge;
// +1,345 brotli (30,565 measured) with unified C++ trackpad wheel pan, cursor-anchored pinch,
// Safari gesture*, and native frame-clock wheel smoothing; no renderer or Skia.
export const TIER1_GESTURES_BROTLI = 31_100
// game template production split build, brotli q11 over resources requested
// through its first scene frame: 213,375 bytes including 62,095 for world.wasm.
// subtracting the 56,724-byte React DOM mount control leaves 156,651 bytes
// against the 156,900 scene cap. optional world kernels and spectral compute load on demand.
export const WORLD_WASM_BROTLI = 62_758

// the closure core's abi wasm with Skia: 2,215,929 measured with One v3's atom font
// families, 197 KB of it the png and jpeg decoders box.cpp reaches through SkCodec
// (closure/build.ts)
// shared native style records and portable mount/culling exports measure 2,273,639.
// the shared surface renderer, text selection and decoration, and scroll
// refresh and stretch paint measure 2,355,956 after the closure link repair.
// the native stylesheet cascade and query runtime measure 2,506,114.
// the native SVG paint and transform motion paths grow it to 2,529,856.
// the runtime ports and native background and border painting measure 2,618,874.
// the core focus owner with keyboard scrolling, and the CSS coverage it merges with, measure 2,677,239.
// native css animation, anchors, counters, inline layout and view transitions in
// the Wave 76 runtime integration measure 2,765,100 on linux and 2,770,818 on mac.
// the linux map build grew by 95,656 brotli bytes over Wave 76 alone. the map shows
// +279,149 raw bytes in paint/composition, +176,470 other LTO/C++, +62,651
// layout/Yoga, +43,594 CSS/style and +24,124 across the other code areas.
// the fixed-boundary layout and text measure cache measure 2,821,075 on linux;
// the preceding main baseline is 2,818,654.
// the shared renderer baseline measures 2,893,721 on linux. native DOM
// propagation adds 1,238 bytes, for 2,894,959 with the route records.
// the merged bridge and portal runtime builds to 2,913,230 on macOS.
// the trunk's native DOM role/focus and accessibility move into the core
// measures 2,923,594; recorded once with the trunk adoption (nate, 2026-11-30).
// with world and platform services loaded separately, the Composer and phone
// chat closure measures 2,902,127 on macOS. the cap keeps about 8 KB of room.
// css visibility, text breaks and deferred length resolution measure 2,916,782 on linux.
// native css anchor sizes and keyframe tracks measure 2,923,123 on linux.
// calc() after animations, android host rules and pager edge swipes measure 2,925,194 on linux.
// the paint and publish fast paths, captureElement and gesture scroll cooperation measure
// 2,927,569; the cap keeps about 8 KB of room (nate, 2026-12-07).
export const TIER3_WASM_BROTLI = 2_936_000

// stage delegates jpeg, webp, gif, and text editing chrome to the browser.
export const STAGE_WASM_BROTLI = 2_750_000

// the Skia-free core's light wasm: 118,290 measured, with css block layout, floats,
// host measurement, paragraph, list and startup records (the browser shapes its
// text, so it links no attributed text record), batched input and the
// UIKit kernels, Android nested motion and parent negotiation. unreachable arena kinds, swiftui and
// inline layout and tracing stay out through the closure's build flags.
// core-owned generational values, dependency edges and transactional text/style bindings
// add 3,859 bytes to the current 123,314-byte branch baseline. One v3's native gesture
// arena, arbitration and pointer arena, value slots, list and mount stream bring it to
// 155,158 measured. portable mount exports, list epochs and culling measure 162,032.
export const TIER2_WASM_BROTLI = 165_000

// dawn's browser bindings plus the nested-scroll host import measure 13,035 bytes
export const TIER3_GPU_GLUE_BROTLI = 13_400
