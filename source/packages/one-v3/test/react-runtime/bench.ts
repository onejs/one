import { heapStats } from 'bun:jsc'
import { createElement, startTransition, useState } from 'react'
import { counterChain, list, sparseCounter } from './fixtures'
import { memoryContainer, textContent } from './memory'
import { createOneRoot } from './one'
import { createStockRoot } from './stock'

const count = Number(process.argv[2] ?? 40)
if (!Number.isSafeInteger(count) || count < 1)
  throw new Error('expected a positive iteration count')
const arm = process.argv[3]
if (arm && arm !== 'stock' && arm !== 'one') throw new Error('expected stock or one')
const warmup = Number(process.argv[4] ?? 10)
if (!Number.isSafeInteger(warmup) || warmup < 0)
  throw new Error('expected a non-negative warmup count')

const renderers = [
  ['react-19.3', createStockRoot, 'stock'],
  ['one', createOneRoot, 'one'],
] as const
const forward = list(128)
const reports = []
for (const [renderer, createRoot, entry] of renderers) {
  if (arm && entry !== arm) continue
  const root = createRoot(memoryContainer())
  const chain = counterChain(50)
  const sparse = sparseCounter(128)
  const reverse = list(128, true)
  function measure(operation: string, run: (index: number) => void) {
    for (let i = 0; i < warmup; i++) run(i)
    const start = performance.now()
    for (let i = 0; i < count; i++) run(i)
    return [operation, (performance.now() - start) / count]
  }
  const mount = measure('mount/unmount', () => {
    root.flush(() => root.render(forward))
    root.flush(() => root.render(null))
  })
  root.flush(() => root.render(chain.element))
  const deepUpdate = measure('deep state update', () => root.flush(chain.update))
  root.flush(() => root.render(sparse.element))
  const sparseUpdate = measure('sparse state update', () => root.flush(sparse.update))
  root.flush(() => root.render(forward))
  const reorder = measure('keyed reorder', (index) =>
    root.flush(() => root.render(index % 2 ? forward : reverse)),
  )
  root.flush(() => root.render(null))

  let interrupted = 0
  let tapMilliseconds = 0
  let tapToCommit = 0
  for (let sample = 0; sample < 3; sample++) {
    const container = memoryContainer()
    const concurrent = createRoot(container)
    let begin = () => {}
    let tap = () => {}
    let queued = false
    let tapped = false
    let committedTap = false
    let finished = false
    let queuedAt = 0
    const complete = Promise.withResolvers<void>()
    container.notify = () => {
      const text = textContent(container)
      if (text === '1' && !committedTap) {
        committedTap = true
        tapToCommit += performance.now() - queuedAt
      }
      if (!finished && text.endsWith('ready')) {
        if (committedTap) interrupted++
        finished = true
        if (tapped) complete.resolve()
      }
    }
    function Row() {
      if (!queued) {
        queued = true
        queuedAt = performance.now()
        setTimeout(() => {
          tapMilliseconds += performance.now() - queuedAt
          tapped = true
          concurrent.flush(tap)
          if (finished) complete.resolve()
        }, 0)
      }
      const start = performance.now()
      while (performance.now() - start < 0.015) {}
      return null
    }
    function Scene() {
      const [show, setShow] = useState(false)
      const [presses, setPresses] = useState(0)
      begin = () => setShow(true)
      tap = () => setPresses(1)
      return createElement(
        'main',
        null,
        presses,
        show
          ? Array.from({ length: 500 }, (_, key) => createElement(Row, { key }))
          : null,
        show ? 'ready' : '',
      )
    }
    concurrent.flush(() => concurrent.render(createElement(Scene)))
    startTransition(begin)
    await complete.promise
    concurrent.flush(() => concurrent.render(null))
  }
  const bundle = await Bun.build({
    entrypoints: [new URL(`./${entry}.ts`, import.meta.url).pathname],
    target: 'browser',
    minify: true,
    define: { 'process.env.NODE_ENV': '"production"' },
  })
  if (!bundle.success) throw new Error(bundle.logs.join('\n'))
  reports.push({
    entry,
    result: {
      renderer,
      iterations: count,
      millisecondsPerOperation: Object.fromEntries([
        mount,
        deepUpdate,
        sparseUpdate,
        reorder,
      ]),
      meanTapDelayMs: tapMilliseconds / 3,
      meanTapToCommitMs: interrupted === 3 ? tapToCommit / 3 : null,
      transitionsInterrupted: interrupted,
      bundledBytes: bundle.outputs.reduce((size, output) => size + output.size, 0),
    },
  })
}

// both arms must see the same JSC allocation state.
const [first, second] = arm === 'one' ? [renderers[1], renderers[0]] : renderers
for (const [, createRoot] of [first, second]) {
  const root = createRoot(memoryContainer())
  for (let i = 0; i < Math.max(1000, warmup); i++) {
    root.flush(() => root.render(forward))
    root.flush(() => root.render(null))
  }
}
const retained = {
  stock: { retainedBytesPer128NodeList: 0, retainedBytesAfterUnmountPerList: 0 },
  one: { retainedBytesPer128NodeList: 0, retainedBytesAfterUnmountPerList: 0 },
}
function liveBytes() {
  Bun.gc(true)
  return heapStats().heapSize
}
for (const [, createRoot, entry] of [first, second, second, first]) {
  const roots = Array.from({ length: 256 }, () => createRoot(memoryContainer()))
  const initial = liveBytes()
  for (const root of roots) root.flush(() => root.render(forward))
  retained[entry].retainedBytesPer128NodeList +=
    (liveBytes() - initial) / (2 * roots.length)
  for (const root of roots) {
    root.flush(() => root.render(null))
    root.flushEffects()
  }
  retained[entry].retainedBytesAfterUnmountPerList +=
    (liveBytes() - initial) / (2 * roots.length)
}
for (const { entry, result } of reports) {
  console.log(
    JSON.stringify({
      ...result,
      ...retained[entry],
      ...(arm && { matchedHeap: retained }),
    }),
  )
}
