// shares oxc's compiled module with workers as the bundler does ('shared'), or has each compile its own ('own')
import { Worker, isMainThread, workerData, parentPort } from 'node:worker_threads'
import { readFileSync } from 'node:fs'
import { brotliDecompressSync } from 'node:zlib'
import { resolve } from 'node:path'
const oxc = resolve('packages/one-bundler/src/oxc.ts')
if (isMainThread) {
  const mode = process.argv[2] ?? 'shared'
  const { getOxcModule, oxcWasmPath } = await import(oxc)
  const payload = mode === 'shared' ? getOxcModule() : brotliDecompressSync(readFileSync(oxcWasmPath))
  console.log(mode, 'main ready')
  for (let round = 0; round < 3; round++) {
    const workers = Array.from({ length: 4 }, (_, index) => new Worker(new URL(import.meta.url), { workerData: { payload, index } }))
    const replies = await Promise.all(workers.map((worker) => new Promise((done, fail) => {
      worker.on('message', (message) => { if (String(message).startsWith('done')) done(message); else console.log(message) })
      worker.once('error', fail)
      worker.once('exit', (code) => done('exit ' + code))
    })))
    await Promise.all(workers.map((worker) => worker.terminate()))
    console.log(mode, 'round', round, JSON.stringify(replies))
  }
  console.log(mode, 'workers ok')
  process.exit(0)
} else {
  const { index, payload } = workerData
  parentPort!.postMessage(`worker ${index} started`)
  const { initializeOxc, parseSync } = await import(oxc)
  initializeOxc(payload instanceof WebAssembly.Module ? payload : new WebAssembly.Module(payload))
  parentPort!.postMessage(`worker ${index} initialized`)
  parseSync('a.ts', 'export const a: number = 1')
  parentPort!.postMessage(`done ${index}`)
}
