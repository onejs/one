/// <reference path="../../platform/web/assets.d.ts" />

import wasmUrl from './world-particles.wasm?url'

export function load() {
  return WebAssembly.compileStreaming(fetch(wasmUrl))
}
