/// <reference path="../../platform/web/assets.d.ts" />

import wasmUrl from './world-lighting.wasm?url'

export function load() {
  return WebAssembly.compileStreaming(fetch(wasmUrl))
}
