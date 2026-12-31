import { isWebKit } from './webkit'
import { wgslFor } from './wgslFor'

type Plain = GPUBindGroupLayoutDescriptor
type Job = {
  id: number
  kind: 'createRenderPipelineAsync' | 'createComputePipelineAsync'
  layouts: (Plain | null)[] | 'auto'
  modules: string[]
  // the pipeline descriptor, with a shader module's index in place of the module
  descriptor: Record<string, unknown>
}

const worker = /* js */ `
let ready
const make = async (requiredFeatures) =>
  (await navigator.gpu.requestAdapter()).requestDevice({ requiredFeatures })
onmessage = async ({ data }) => {
  if (data.requiredFeatures) {
    ready = make(data.requiredFeatures)
    await ready
    return postMessage('ready')
  }
  try {
    const device = await ready
    const modules = data.modules.map((code) => device.createShaderModule({ code }))
    const descriptor = data.descriptor
    for (const stage of ['vertex', 'fragment', 'compute'])
      if (descriptor[stage]) descriptor[stage].module = modules[descriptor[stage].module]
    descriptor.layout =
      data.layouts === 'auto'
        ? 'auto'
        : device.createPipelineLayout({
            bindGroupLayouts: data.layouts.map((l) => l && device.createBindGroupLayout(l)),
          })
    await device[data.kind](descriptor)
  } catch {}
  postMessage(data.id)
}
`

const prepared = new WeakSet<GPUDevice>()

// how many pipelines a scene may ask for at once. the workers below keep their own queue, and
// a longer one in front of them keeps every worker busy.
export const pipelinesInFlight = () => (isWebKit() ? 32 : 8)

// WebKit builds a pipeline on the page's one graphics queue, so a scene's programs build in a
// row and hold up its frames. it does build in parallel for separate workers, and Metal then
// hands the finished program to this device from its cache. a lane that fails costs nothing but
// its head start: the device below builds the pipeline either way and reports any error.
export function compilePipelinesInWorkers(device: GPUDevice) {
  if (!isWebKit() || prepared.has(device)) return
  prepared.add(device)
  const layouts = new WeakMap<GPUBindGroupLayout, Plain>()
  const pipelineLayouts = new WeakMap<GPUPipelineLayout, (GPUBindGroupLayout | null)[]>()
  const trimmedLayouts = new WeakMap<GPUPipelineLayout, Map<string, GPUPipelineLayout>>()
  const sources = new WeakMap<GPUShaderModule, string>()
  const waiting = new Map<number, () => void>()
  const modules = new Map<string, GPUShaderModule>()
  type Lane = { worker: Worker; ready: boolean; busy: boolean }
  let lanes: Lane[] = []
  let queue: Job[] = []
  let next = 0
  let idle: ReturnType<typeof setTimeout> | undefined
  let blocked = false

  const close = () => {
    for (const { worker } of lanes) worker.terminate()
    lanes = []
    queue = []
    modules.clear()
    for (const done of waiting.values()) done()
    waiting.clear()
  }
  // each lane holds a device. give its memory back once the scene has its programs.
  const closeAfter = (ms: number) => {
    clearTimeout(idle)
    idle = setTimeout(close, ms)
  }
  const feed = (lane: Lane) => {
    const job = queue.shift()
    lane.busy = Boolean(job)
    if (job) lane.worker.postMessage(job)
  }
  const open = () => {
    const url = URL.createObjectURL(new Blob([worker], { type: 'text/javascript' }))
    lanes = Array.from({ length: Math.min(8, navigator.hardwareConcurrency) }, () => {
      const lane: Lane = { worker: new Worker(url), ready: false, busy: false }
      lane.worker.onmessage = ({ data }) => {
        feed(lane)
        if (data === 'ready') return void (lane.ready = true)
        waiting.get(data)?.()
        waiting.delete(data)
        if (!waiting.size) closeAfter(3000)
      }
      // a page's security policy may refuse the worker.
      lane.worker.onerror = () => {
        blocked = true
        close()
      }
      lane.worker.postMessage({ requiredFeatures: [...device.features] })
      return lane
    })
    URL.revokeObjectURL(url)
    closeAfter(30_000)
  }
  const build = (job: Omit<Job, 'id'>) =>
    new Promise<void>((resolve) => {
      if (blocked) return resolve()
      if (!lanes.length) open()
      // a worker that never starts reports nothing, so wait only once one has.
      if (!lanes.some((lane) => lane.ready)) return resolve()
      clearTimeout(idle)
      const id = next++
      waiting.set(id, resolve)
      queue.push({ ...job, id })
      const free = lanes.find((lane) => lane.ready && !lane.busy)
      if (free) feed(free)
    })

  // a scene asks for its first pipelines once its files arrive. have the workers ready by then.
  open()

  const { createBindGroupLayout, createPipelineLayout, createShaderModule } = device
  device.createBindGroupLayout = (descriptor) => {
    const layout = createBindGroupLayout.call(device, descriptor)
    layouts.set(layout, { entries: [...descriptor.entries] })
    return layout
  }
  device.createPipelineLayout = (descriptor) => {
    const groups = [...descriptor.bindGroupLayouts]
    const layout = createPipelineLayout.call(device, {
      ...descriptor,
      bindGroupLayouts: groups,
    })
    pipelineLayouts.set(
      layout,
      groups.map((group) => group ?? null),
    )
    return layout
  }
  device.createShaderModule = (descriptor) => {
    const module = createShaderModule.call(device, descriptor)
    sources.set(module, descriptor.code)
    return module
  }

  const trim = <T extends GPUProgrammableStage>(stage: T) => {
    const source = sources.get(stage.module)
    if (source === undefined || !stage.entryPoint) return { stage, code: undefined }
    const roots = [stage.entryPoint, ...Object.keys(stage.constants ?? {})]
    const code = wgslFor(source, roots)
    let module = modules.get(code)
    if (!module) modules.set(code, (module = createShaderModule.call(device, { code })))
    return { stage: { ...stage, module }, code }
  }
  // bindings a program never reads make WebKit up to five times slower to build it. a group it
  // uses none of can be left out of its layout, whatever the pass has bound there.
  const trimLayout = (layout: GPUPipelineLayout, codes: string[]) => {
    const groups = pipelineLayouts.get(layout)
    if (!groups) return
    const used = groups.map((group, i) =>
      codes.some((code) => code.includes(`@group(${i})`)) ? group : null,
    )
    const plain = used.map((group) => (group ? layouts.get(group) : null))
    if (!plain.every((group) => group !== undefined)) return
    let made = trimmedLayouts.get(layout)
    if (!made) trimmedLayouts.set(layout, (made = new Map()))
    const key = used.map(Boolean).join()
    let trimmed = made.get(key)
    if (!trimmed) {
      trimmed = createPipelineLayout.call(device, { bindGroupLayouts: used })
      made.set(key, trimmed)
    }
    return { layout: trimmed, plain }
  }
  // builds in a worker what this device is about to ask for, and returns the layout to ask with.
  const prepare = async (
    kind: Job['kind'],
    layout: GPUPipelineLayout | 'auto',
    stages: Record<string, ReturnType<typeof trim> | undefined>,
    rest: Record<string, unknown>,
  ) => {
    const codes: string[] = []
    const descriptor: Record<string, unknown> = { ...rest }
    for (const [name, trimmed] of Object.entries(stages)) {
      if (!trimmed) continue
      if (trimmed.code === undefined) return layout
      descriptor[name] = { ...trimmed.stage, module: codes.push(trimmed.code) - 1 }
    }
    const slim = layout === 'auto' ? { layout, plain: layout } : trimLayout(layout, codes)
    if (!slim) return layout
    await build({ kind, layouts: slim.plain, modules: codes, descriptor })
    return slim.layout
  }
  const { createRenderPipelineAsync, createComputePipelineAsync } = device
  device.createRenderPipelineAsync = async (descriptor) => {
    const { layout, vertex, fragment, ...rest } = descriptor
    const stages = { vertex: trim(vertex), fragment: fragment && trim(fragment) }
    return createRenderPipelineAsync.call(device, {
      ...rest,
      layout: await prepare('createRenderPipelineAsync', layout, stages, rest),
      vertex: stages.vertex.stage,
      fragment: stages.fragment?.stage,
    })
  }
  device.createComputePipelineAsync = async (descriptor) => {
    const { layout, compute, ...rest } = descriptor
    const trimmed = trim(compute)
    return createComputePipelineAsync.call(device, {
      ...rest,
      layout: await prepare(
        'createComputePipelineAsync',
        layout,
        { compute: trimmed },
        rest,
      ),
      compute: trimmed.stage,
    })
  }
}
