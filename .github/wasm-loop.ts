// compiles oxc's Wasm repeatedly from brotli output, a copy of it, or a raw file
import { readFileSync } from 'node:fs'
import { brotliDecompressSync } from 'node:zlib'
const mode = process.argv[2]
const br = 'packages/one-bundler/vendor/oxc/oxc.wasm.br'
const raw = process.argv[3]
const bytes =
  mode === 'raw' ? readFileSync(raw) : mode === 'copy' ? Uint8Array.from(brotliDecompressSync(readFileSync(br))) : brotliDecompressSync(readFileSync(br))
const modules = []
for (let i = 0; i < 6; i++) {
  modules.push(new WebAssembly.Module(bytes))
  console.log(mode, 'module', i, WebAssembly.Module.exports(modules[i]).length)
}
console.log(mode, 'ok')
