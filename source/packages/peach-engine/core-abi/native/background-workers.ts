type BackgroundJob = {
  id: number
  module: string
  args: unknown[]
  resolve: (value: unknown) => void
  reject: (error: Error) => void
}
type BackgroundReply =
  | { id: number; ok: true; value: unknown }
  | { id: number; ok: false; error: string }
type BackgroundWorker = {
  module: string
  worker: Worker
  job?: BackgroundJob
}

function createBackgroundPool(createWorker: (module: string) => Worker) {
  const queue: BackgroundJob[] = []
  const workers = new Set<BackgroundWorker>()
  let nextJob = 0

  function close(slot: BackgroundWorker) {
    workers.delete(slot)
    slot.worker.terminate()
  }

  function start(module: string) {
    const worker = createWorker(module)
    const slot: BackgroundWorker = { module, worker }
    workers.add(slot)
    const fail = (error: Error) => {
      if (!workers.has(slot)) return
      close(slot)
      slot.job?.reject(error)
      dispatch()
    }
    worker.onerror = (event) => {
      event.preventDefault()
      fail(new Error(event.message))
    }
    worker.addEventListener('close', () => fail(new Error('background worker closed')))
    worker.addEventListener('messageerror', () =>
      fail(new Error('could not read the background result')),
    )
    worker.onmessage = ({ data }: MessageEvent<BackgroundReply>) => {
      const job = slot.job
      if (!workers.has(slot) || !job || job.id !== data.id) return
      slot.job = undefined
      if (data.ok) job.resolve(data.value)
      else job.reject(new Error(data.error))
      dispatch()
    }
    return slot
  }

  function dispatch() {
    while (queue.length) {
      const job = queue[0]!
      let available: BackgroundWorker | undefined
      for (const slot of workers) {
        if (slot.job) continue
        available = slot
        if (slot.module === job.module) break
      }
      if (!available && workers.size === 2) return
      queue.shift()
      try {
        if (available?.module !== job.module) {
          if (workers.size === 2 && available) close(available)
          available = start(job.module)
        }
        available.job = job
        available.worker.postMessage({ id: job.id, args: job.args })
      } catch (error) {
        if (available) available.job = undefined
        job.reject(error instanceof Error ? error : new Error(String(error)))
      }
    }
  }

  const call = (module: string, args: unknown[]) =>
    new Promise<unknown>((resolve, reject) => {
      let busy = workers.size === 2
      for (const slot of workers) if (!slot.job) busy = false
      queue.push({
        id: ++nextJob,
        module,
        args: busy ? structuredClone(args) : args,
        resolve,
        reject,
      })
      dispatch()
    })

  function closeAll() {
    const error = new Error('background workers closed')
    for (const slot of [...workers]) {
      close(slot)
      slot.job?.reject(error)
    }
    for (const job of queue.splice(0)) job.reject(error)
  }

  return { call, close: closeAll }
}

declare global {
  var __oneBackgroundCall: (module: string, args: unknown[]) => Promise<unknown>
  var __oneBackgroundWorker: (module: string) => Worker
}

// up to two workers, started on demand, shared by every background function of the app
export function createBackgroundWorkers(createWorker: (module: string) => Worker) {
  let pool: ReturnType<typeof createBackgroundPool> | undefined
  return {
    worker: createWorker,
    call(module: string, args: unknown[]) {
      pool ??= createBackgroundPool(createWorker)
      return pool.call(module, args)
    },
    close() {
      pool?.close()
      pool = undefined
    },
  }
}

export function installBackgroundWorkers(development: boolean, main?: string) {
  // in development the server supplies the body of the embedded worker
  function createWorker(module: string) {
    const entry = development ? 'one-background-dev-worker.ts' : module
    const worker = new Worker(new URL(entry, Bun.pathToFileURL(main ?? Bun.main)))
    if (development) worker.postMessage(module)
    return worker
  }

  const workers = createBackgroundWorkers(createWorker)
  globalThis.__oneBackgroundWorker = workers.worker
  globalThis.__oneBackgroundCall = workers.call
  return workers.close
}
