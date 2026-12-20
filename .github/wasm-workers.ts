// shares oxc's compiled module with workers as the bundler does, without the rest of bundling
import { Worker, isMainThread, workerData, parentPort } from 'node:worker_threads'
import { resolve } from 'node:path'
const oxc = resolve('packages/one-bundler/src/oxc.ts')
if (isMainThread) {
  const { getOxcModule } = await import(oxc)
  const module = getOxcModule()
  for (let round = 0; round < 3; round++) {
    const workers = Array.from({ length: 4 }, () => new Worker(new URL(import.meta.url), { workerData: { module } }))
    const replies = await Promise.all(workers.map((worker) => new Promise((done, fail) => {
      worker.once('message', done)
      worker.once('error', fail)
    })))
    await Promise.all(workers.map((worker) => worker.terminate()))
    console.log('round', round, JSON.stringify(replies))
  }
  console.log('workers ok')
} else {
  const { initializeOxc, parseSync } = await import(oxc)
  initializeOxc(workerData.module)
  const parsed = parseSync?.('a.ts', 'export const a: number = 1')
  parentPort!.postMessage(parsed ? 'parsed' : 'initialized')
}
