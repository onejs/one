import { availableParallelism } from 'node:os'
import { parentPort, Worker, workerData } from 'node:worker_threads'
import { scanModuleInput, scanModuleOutput } from './moduleSyntax'
import { getOxcModule, initializeOxc, transformSync } from './oxc'
import { typedRouteDeclarations } from './typedRouteDeclarations'

export function compileReact(path: string, source: string, reportDiagnostics = false) {
  return transformSync(path, source, {
    jsx: 'preserve',
    typescript: 'preserve',
    sourcemap: true,
    reactCompiler: {
      target: '19',
      environment: { enableCustomTypeDefinitionForReanimated: true },
      reportDiagnostics,
    },
  })
}

function compileReactAndScan(path: string, source: string, inputPath?: string) {
  const result = compileReact(path, source)
  return {
    result,
    input:
      inputPath && !result.fatal
        ? scanModuleInput(inputPath, result.code, true)
        : undefined,
  }
}

type Operations = {
  react: typeof compileReactAndScan
  input: typeof scanModuleInput
  output: typeof scanModuleOutput
  routes: typeof typedRouteDeclarations
}
type Operation = keyof Operations
type Request = {
  [K in Operation]: { operation: K; args: Parameters<Operations[K]> }
}[Operation]
type Result = {
  [K in Operation]: { operation: K; value: ReturnType<Operations[K]> }
}[Operation]
type Reply = Result | { error: string }
type Job = {
  request: Request
  receive: (reply: Reply) => void
  reject: (error: Error) => void
}

type Slot = { worker: Worker; job?: Job }

const limit = Math.min(4, availableParallelism() - 1)
const workers = new Set<Slot>()
const queue: Job[] = []

function run(request: Request): Result {
  switch (request.operation) {
    case 'react':
      return { operation: 'react', value: compileReactAndScan(...request.args) }
    case 'input':
      return { operation: 'input', value: scanModuleInput(...request.args) }
    case 'output':
      return { operation: 'output', value: scanModuleOutput(...request.args) }
    case 'routes':
      return { operation: 'routes', value: typedRouteDeclarations(...request.args) }
  }
}

if (workerData?.oxcModule instanceof WebAssembly.Module && parentPort) {
  initializeOxc(workerData.oxcModule)
  const port = parentPort
  port.on('message', (request: Request) => {
    let reply: Reply
    try {
      reply = run(request)
    } catch (error) {
      reply = { error: String(error) }
    }
    port.postMessage(reply)
  })
}

function startWorker() {
  const worker = new Worker(new URL(import.meta.url), {
    execArgv: [],
    workerData: { oxcModule: getOxcModule() },
  })
  const slot: Slot = { worker }
  workers.add(slot)
  worker.on('message', (reply: Reply) => {
    const job = slot.job
    slot.job = undefined
    worker.unref()
    job?.receive(reply)
    dispatch()
  })
  const retire = (error: Error) => {
    if (!workers.delete(slot)) return
    slot.job?.reject(error)
    dispatch()
  }
  worker.on('error', (error: Error) => {
    void worker.terminate()
    retire(error)
  })
  worker.on('exit', (code) => retire(new Error(`Oxc worker exited (${code})`)))
  return slot
}

function dispatch() {
  while (queue.length) {
    let slot = [...workers].find(({ job }) => !job)
    if (!slot && workers.size >= limit) return
    const job = queue.shift()!
    try {
      slot ??= startWorker()
      slot.job = job
      slot.worker.ref()
      slot.worker.postMessage(job.request)
    } catch (error) {
      if (slot) {
        workers.delete(slot)
        void slot.worker.terminate()
      }
      job.reject(error instanceof Error ? error : new Error(String(error)))
    }
  }
}

type ResultOf<K extends Operation> = ReturnType<Operations[K]>

export function runOxcInBackground(
  request: Extract<Request, { operation: 'react' }>,
): ResultOf<'react'> | Promise<ResultOf<'react'>>
export function runOxcInBackground(
  request: Extract<Request, { operation: 'input' }>,
): ResultOf<'input'> | Promise<ResultOf<'input'>>
export function runOxcInBackground(
  request: Extract<Request, { operation: 'output' }>,
): ResultOf<'output'> | Promise<ResultOf<'output'>>
export function runOxcInBackground(
  request: Extract<Request, { operation: 'routes' }>,
): ResultOf<'routes'> | Promise<ResultOf<'routes'>>
export function runOxcInBackground(request: Request) {
  if (limit < 1) return run(request).value
  return new Promise<Result['value']>((resolve, reject) => {
    queue.push({
      request,
      receive(reply) {
        if ('error' in reply) reject(new Error(reply.error))
        else if (reply.operation === request.operation) resolve(reply.value)
        else reject(new Error('Unexpected Oxc result'))
      },
      reject,
    })
    dispatch()
  })
}
