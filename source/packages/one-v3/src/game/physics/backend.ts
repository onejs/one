/// <reference path="../../platform/web/assets.d.ts" />

import wasmUrl from './physics.wasm?url'
import { columnWidths, type CreatePhysics, type PhysicsDriver } from './physicsContract'

type Allocation = { world: number; scratch: number; bytes: number }

let loading: Promise<ReturnType<typeof instantiate>> | undefined

export const createPhysics: CreatePhysics = async (gravity, components) => {
  const host = await (loading ??= WebAssembly.compileStreaming(fetch(wasmUrl))
    .then(instantiate)
    .catch((error: unknown) => {
      loading = undefined
      throw error
    }))
  return host(gravity, components)
}

function instantiate(module: WebAssembly.Module) {
  let memory: WebAssembly.Memory
  const { exports } = new WebAssembly.Instance(module, {
    wasi_snapshot_preview1: {
      clock_time_get(_clock: number, _precision: bigint, at: number) {
        new DataView(memory.buffer).setBigUint64(
          at,
          BigInt(Math.round(performance.now() * 1e6)),
          true,
        )
        return 0
      },
    },
    env: {
      emscripten_notify_memory_growth() {},
    },
  })
  if (!(exports.memory instanceof WebAssembly.Memory))
    throw new Error('physics Wasm has no memory')
  memory = exports.memory
  function method(name: string) {
    const fn = exports[name]
    if (typeof fn !== 'function') throw new Error(`missing physics Wasm export ${name}`)
    return fn
  }
  method('_initialize')()
  const malloc = method('malloc')
  const free = method('free')
  const create = method('one_physics_create')
  const destroy = method('one_physics_destroy')
  const step = method('one_physics_step')
  const raycast = method('one_physics_raycast')
  const contacts = method('one_physics_contacts')
  const contactCount = method('one_physics_contact_count')
  const cleanup = new FinalizationRegistry<Allocation>(({ world, scratch }) => {
    destroy(world)
    free(scratch)
  })

  const bytes = (at: number, length: number) => new Uint8Array(memory.buffer, at, length)
  const allocate = (length: number) => {
    const at: number = malloc(length) >>> 0
    if (!at) throw new Error('one/game/physics Wasm is out of memory')
    return at
  }

  return function createWorld(
    gravity: Float32Array,
    components: Uint32Array,
  ): PhysicsDriver {
    const block: Allocation = { world: 0, scratch: allocate(64), bytes: 64 }
    new Float32Array(memory.buffer, block.scratch, 3).set(gravity)
    new Uint32Array(memory.buffer, block.scratch + 12, 5).set(components)
    block.world = create(block.scratch, block.scratch + 12) >>> 0
    if (!block.world) {
      free(block.scratch)
      throw new Error('one/game/physics invalid World configuration')
    }

    function update(
      extent: number,
      dt: number,
      epoch: number,
      columns: ArrayBufferView[],
    ) {
      const header = columnWidths.length * 4
      const length =
        header + columnWidths.reduce((words, width) => words + width, 0) * extent * 4
      if (length > block.bytes) {
        const at = allocate(length)
        free(block.scratch)
        block.scratch = at
        block.bytes = length
      }
      const offsets: number[] = []
      const views: Uint8Array[] = []
      let at = block.scratch + header
      for (let i = 0; i < columnWidths.length; i++) {
        const source = columns[i]
        const view = new Uint8Array(
          source.buffer,
          source.byteOffset,
          columnWidths[i] * extent * 4,
        )
        bytes(at, view.length).set(view)
        offsets.push(at)
        views.push(view)
        at += view.length
      }
      new Uint32Array(memory.buffer, block.scratch, columnWidths.length).set(offsets)
      const range: number = step(block.world, extent, dt, epoch, block.scratch)
      if (range >= 0) {
        for (let i = 10; i < views.length; i++)
          views[i].set(bytes(offsets[i], views[i].length))
      }
      return range
    }

    function call(
      op: 0,
      extent: number,
      dt: number,
      epoch: number,
      ...columns: ArrayBufferView[]
    ): number
    function call(op: 1, ray: Float32Array): ArrayBuffer | undefined
    function call(op: 2): ArrayBuffer
    function call(
      op: 0 | 1 | 2,
      a?: number | Float32Array,
      dt = 0,
      epoch = 0,
      ...columns: ArrayBufferView[]
    ) {
      if (op === 0 && typeof a === 'number') return update(a, dt, epoch, columns)
      if (op === 1 && a instanceof Float32Array) {
        new Float32Array(memory.buffer, block.scratch, 7).set(a)
        const hit = block.scratch + 28
        if (raycast(block.world, block.scratch, hit)) return bytes(hit, 32).slice().buffer
      }
      if (op === 2)
        return bytes(contacts(block.world) >>> 0, contactCount(block.world) * 40).slice()
          .buffer
    }
    cleanup.register(call, block)
    return call
  }
}
