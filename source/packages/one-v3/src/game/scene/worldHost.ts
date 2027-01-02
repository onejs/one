import { prepareDirectWebGpu } from '@one/runtime/globals/browser-webgpu/direct-webgpu'
import enums from '@one/runtime/globals/browser-webgpu/webgpu-enums.json' with { type: 'json' }
import { PeachError, PeachStatus, statusOf } from '@one/runtime/globals/core-status'
import type { ColumnView, NativeWorld, WorldFeature } from '../nativeStorage'
import type { Assets, Resources, NativeScene, Targets } from './nativeScene'
export interface WorldAttachment {
  readonly active: boolean
  close(): void
  wake(): void
}

const encoder = new TextEncoder()
const decoder = new TextDecoder()
const bytesOf = (view: ArrayBufferView) =>
  new Uint8Array(view.buffer, view.byteOffset, view.byteLength)

function check(status: number) {
  if (status !== PeachStatus.ok) throw new PeachError(statusOf(status), 'world-v1 call')
}

function uint(value: unknown, max = 0xffffffff): number {
  if (
    typeof value === 'number' &&
    Number.isSafeInteger(value) &&
    value >= 0 &&
    value <= max
  )
    return value
  throw new PeachError(PeachStatus.invalid, 'world-v1 argument')
}

function record(value: unknown, length: number, floats = false): Uint8Array {
  if (
    value instanceof Float32Array &&
    floats &&
    value.length === length &&
    value.every(Number.isFinite)
  )
    return bytesOf(value)
  if (value instanceof Uint32Array && !floats && value.length === length)
    return bytesOf(value)
  throw new PeachError(PeachStatus.invalid, 'world-v1 record')
}

export function createWorldHost(
  module: WebAssembly.Module,
  loadFeature: (feature: WorldFeature) => Promise<WebAssembly.Module>,
  webGpuClasses?: Parameters<typeof prepareDirectWebGpu>[1],
) {
  const gpu = prepareDirectWebGpu(enums, webGpuClasses, false)
  // the world reader passes string literals at fixed addresses in this module.
  const propertyNames = new Map<number, string>()
  const activePlayers = new Set<number>()
  let profileDone: Function | undefined
  let memory: WebAssembly.Memory
  const instance = new WebAssembly.Instance(module, {
    env: {
      ...Object.fromEntries(
        Object.entries(gpu.imports.peachWebGpu).map(([name, fn]) => [
          'peach_gpu_' + name,
          fn,
        ]),
      ),
      world_property(value: unknown, pointer: number, size: number) {
        if (value === null || typeof value !== 'object') return
        let name = propertyNames.get(pointer)
        if (name === undefined) {
          name = decoder.decode(
            new Uint8Array(memory.buffer, pointer >>> 0, size).slice(),
          )
          propertyNames.set(pointer, name)
        }
        return Reflect.get(value, name)
      },
      world_index(value: unknown, index: number) {
        return Array.isArray(value) ? value[index] : undefined
      },
      world_number: (value: unknown) => (typeof value === 'number' ? value : NaN),
      world_boolean: Boolean,
      world_absent: (value: unknown) => value == null,
      world_is_array: Array.isArray,
      world_invoke(callback: unknown) {
        if (typeof callback === 'function') callback()
      },
      world_read_timestamps(
        buffer: GPUBuffer,
        bytes: number,
        outPtr: number,
        player: number,
        slot: number,
      ) {
        buffer.mapAsync(GPUMapMode.READ, 0, bytes).then(
          () => {
            if (activePlayers.has(player)) {
              const mapped = new BigUint64Array(buffer.getMappedRange(0, bytes))
              new BigUint64Array(memory.buffer, outPtr >>> 0, mapped.length).set(mapped)
              buffer.unmap()
              profileDone?.(player, slot, 1)
            } else {
              buffer.unmap()
            }
          },
          () => {
            if (activePlayers.has(player)) profileDone?.(player, slot, 0)
          },
        )
      },
      emscripten_resize_heap(bytes: number) {
        try {
          memory.grow(Math.ceil((bytes - memory.buffer.byteLength) / 65536))
          return 1
        } catch (error) {
          if (!(error instanceof RangeError)) throw error
          return 0
        }
      },
      _abort_js() {
        throw new Error('world Wasm aborted')
      },
      _setitimer_js: () => 28,
      _emscripten_runtime_keepalive_clear() {},
    },
    wasi_snapshot_preview1: {
      proc_exit(status: number) {
        throw new Error('world Wasm exited with status ' + status)
      },
    },
  })
  const exports = instance.exports
  if (!(exports.memory instanceof WebAssembly.Memory))
    throw new Error('world Wasm exports no memory')
  memory = exports.memory
  const method = (name: string) => {
    const fn = exports[name]
    if (typeof fn !== 'function') throw new Error('missing world Wasm export ' + name)
    return fn
  }
  method('__wasm_call_ctors')()
  gpu.initialize(exports, true)
  const malloc = method('malloc')
  const free = method('free')
  const createWorld = method('peach_web_world_create')
  const destroyWorld = method('peach_world_destroy')
  const addColumn = method('peach_world_add_column')
  const retainColumn = method('peach_world_retain_column')
  const releaseBuffer = method('peach_world_release_buffer')
  const bufferData = method('peach_world_buffer_data')
  const bufferSize = method('peach_world_buffer_size')
  const grow = method('peach_world_grow')
  const commit = method('peach_world_commit_tick')
  const startRenderer = method('peach_web_world_renderer')
  const setTargets = method('peach_web_world_targets')
  const setSettings = method('peach_web_world_settings')
  const setLabels = method('peach_web_world_labels')
  const setAssets = method('peach_web_world_assets')
  const getStats = method('peach_web_world_stats')
  const pause = method('peach_web_world_pause')
  const snapshot = method('peach_web_world_snapshot')
  const setDemand = method('peach_web_world_demand')
  const setFrameLimit = method('peach_web_world_frame_limit')
  const ackFrame = method('peach_web_world_ack_frame')
  const inputWake = method('peach_web_world_input_wake')
  const assetRequests = method('peach_web_world_asset_requests')
  const profileEnable =
    typeof exports.peach_web_world_profile_enable === 'function'
      ? exports.peach_web_world_profile_enable
      : undefined
  const profileRead =
    typeof exports.peach_web_world_profile === 'function'
      ? exports.peach_web_world_profile
      : undefined
  profileDone =
    typeof exports.peach_web_world_profile_done === 'function'
      ? exports.peach_web_world_profile_done
      : undefined
  const event = method('peach_web_world_event')
  const browserPointer = method('peach_web_world_browser_pointer')
  const worldEvent = (owner: number, op: number, value = 0) =>
    event(owner, op, value, 0, 0, 0, 0, 0, 0)
  const worlds = new WeakMap<NativeWorld, number>()
  const finalWorld = new FinalizationRegistry<number>((world) => destroyWorld(world))
  const finalColumn = new FinalizationRegistry<number>((buffer) => releaseBuffer(buffer))

  function scratch<T>(size: number, call: (at: number) => T): T {
    const at = malloc(size) >>> 0
    if (!at && size) throw new PeachError(PeachStatus.noMemory, 'world-v1 memory')
    try {
      return call(at)
    } finally {
      free(at)
    }
  }

  function withRecord<T>(bytes: Uint8Array, call: (at: number) => T): T {
    return scratch(bytes.length, (at) => {
      new Uint8Array(memory.buffer, at, bytes.length).set(bytes)
      return call(at)
    })
  }

  const deferred: Array<Promise<void> | undefined> = []

  function create(capacity: number): NativeWorld {
    const owner: number = createWorld(uint(capacity))
    if (!owner) throw new PeachError(PeachStatus.invalid, 'world-v1 capacity')
    function call(
      op: 0,
      component: number,
      field: number,
      stride: number,
      flags: number,
    ): number
    function call<T extends ArrayBufferView>(
      op: 1,
      column: number,
      type: ColumnView<T>,
    ): T
    function call(op: 2, capacity: number): void
    function call(op: 3, tick: number, dirtyRanges: Uint32Array): void
    function call(op: 4 | 5, value: number, words: Uint32Array): void
    function call(op: 6, feature: WorldFeature): Promise<void>
    function call<T extends ArrayBufferView>(
      op: number,
      a?: number,
      b?: ColumnView<T> | Uint32Array | number,
      c?: number,
      d?: number,
    ) {
      switch (op) {
        case 0:
          return scratch(20, (at) => {
            const layout = new Uint32Array(memory.buffer, at, 5)
            layout.set([uint(a), uint(b), uint(c), uint(d, 1)])
            check(addColumn(owner, at, at + 16))
            return layout[4]!
          })
        case 1: {
          if (typeof b !== 'function') break
          const buffer: number = retainColumn(owner, uint(a))
          if (!buffer) break
          try {
            const view = new b(
              memory.buffer,
              bufferData(buffer) >>> 0,
              bufferSize(buffer) / b.BYTES_PER_ELEMENT,
            )
            finalColumn.register(view, buffer)
            return view
          } catch (error) {
            releaseBuffer(buffer)
            throw error
          }
        }
        case 2:
          return check(grow(owner, uint(a)))
        case 3:
          if (b instanceof Uint32Array && b.length % 3 === 0) {
            withRecord(bytesOf(b), (at) =>
              check(
                commit(owner, BigInt(uint(a, Number.MAX_SAFE_INTEGER)), at, b.length / 3),
              ),
            )
            return
          }
        case 4:
          if (b instanceof Uint32Array) {
            return withRecord(bytesOf(b), (at) =>
              check(
                method('peach_web_world_animation_asset')(owner, uint(a), at, b.length),
              ),
            )
          }
          break
        case 5:
          if (typeof a === 'number' && b instanceof Uint32Array) {
            return withRecord(bytesOf(b), (at) => {
              check(method('peach_web_world_animate')(owner, a, at, b.length))
              b.set(new Uint32Array(memory.buffer, at, b.length))
            })
          }
          break
        case 6:
          if (a === 0 || a === 1 || a === 2 || a === 3 || a === 4) {
            return (deferred[a] ??= loadFeature(a).then((compiled) => {
              new WebAssembly.Instance(compiled, { '': exports })
            }))
          }
          break
      }
      throw new PeachError(PeachStatus.invalid, 'world-v1 call')
    }
    call.index16 = true
    worlds.set(call, owner)
    finalWorld.register(call, owner)
    return call
  }

  function worldHandle(world: NativeWorld) {
    const owner = worlds.get(world)
    if (!owner) throw new PeachError(PeachStatus.invalid, 'world-v1 handle')
    return owner
  }

  function labels(owner: number, rows: [number, string][]) {
    const encoded = rows.map(([id, label]) => ({
      id: uint(id),
      text: encoder.encode(label),
    }))
    const header = encoded.length * 12
    const size = encoded.reduce((total, { text }) => total + text.length, header)
    scratch(size, (at) => {
      const words = new Uint32Array(memory.buffer, at, encoded.length * 3)
      const bytes = new Uint8Array(memory.buffer, at + header, size - header)
      let offset = 0
      encoded.forEach(({ id, text }, index) => {
        words.set([id, offset, text.length], index * 3)
        bytes.set(text, offset)
        offset += text.length
      })
      setLabels(owner, at, encoded.length, at + header)
    })
  }

  function pointers(owner: number): Float64Array {
    const length: number = worldEvent(owner, 4)
    if (!length) return new Float64Array(0)
    return scratch(length * 8, (at) => {
      worldEvent(owner, 4, at)
      return new Float64Array(memory.buffer, at, length).slice()
    })
  }

  function presented(owner: number): Float32Array {
    return scratch(12 * 4, (at) => {
      const length: number = worldEvent(owner, 6, at)
      return new Float32Array(memory.buffer, at, length).slice()
    })
  }

  function renderer(
    {
      canvas,
      context,
    }: {
      canvas: Pick<HTMLCanvasElement, 'width' | 'height'>
      context: {
        configure(configuration: GPUCanvasConfiguration): void
        unconfigure(): void
        getCurrentTexture(): unknown
      }
    },
    world: NativeWorld,
    shader: string,
    schema: Uint32Array,
    resources: Resources,
    attach: (owner: number) => WorldAttachment,
    producer?: {
      port: { postMessage(...args: unknown[]): void }
      frame: { type: string; channel: string; bitmap: null }
      maxInFlight?: number
      completed?: Uint32Array
      onBindAck?: (ack: (count: number) => void) => void
    },
  ) {
    const encoded = encoder.encode(shader)
    const owner: number = withRecord(
      new Uint8Array(schema.buffer, schema.byteOffset, schema.byteLength),
      (layout) =>
        withRecord(encoded, (code) =>
          startRenderer(
            worldHandle(world),
            layout,
            schema.length,
            code,
            encoded.length,
            resources,
            canvas,
            context,
            producer?.port,
            producer && [producer.frame, [null]],
            'bitmap',
            [],
          ),
        ),
    )
    activePlayers.add(owner)
    const attachment = attach(owner)
    if (producer?.maxInFlight) setFrameLimit(owner, uint(producer.maxInFlight))
    function progress(count: number) {
      if (!attachment.active) return false
      const status = ackFrame(owner, uint(count))
      if (status === 1) attachment.wake()
      return status === -1
    }
    let resume: (() => void) | undefined
    producer?.onBindAck?.((count) => {
      if (progress(count) || !resume || !attachment.active) return
      const run = resume
      resume = undefined
      run()
    })
    const completed = producer?.completed
    if (completed) {
      call.backpressured = (ready?: () => void) => {
        const full = progress(Atomics.load(completed, 0))
        resume = full ? ready : undefined
        return full
      }
    }
    let configured = false
    function call(op: 0, width: number, height: number, targets: Targets): void
    function call(
      op: 1,
      settings: Float32Array,
      cameras: Uint32Array,
      acknowledged: boolean,
    ): void
    function call(op: 2): Float64Array
    function call(op: 3 | 4): void
    function call(op: 5, names: [number, string][]): void
    function call(op: 6, update: Assets): void
    function call(op: 7): Float64Array
    function call(op: 8): void
    function call(op: 9): Float32Array
    function call(op: 10, onDemand: boolean): void
    function call(op: 11): void
    function call(op: 11, wake: () => void, report: boolean): boolean
    function call(op: 12, entity: number): Float32Array
    function call(op: 13): Uint32Array | undefined
    function call(op: 14): Float32Array
    function call(op: 16, enabled: boolean): void
    function call(op: 17): Float32Array
    function call(
      ...args:
        | [0, number, number, Targets]
        | [1, Float32Array, Uint32Array, boolean]
        | [2]
        | [3 | 4]
        | [5, [number, string][]]
        | [6, Assets]
        | [7 | 8 | 9]
        | [10, boolean]
        | [11]
        | [11, () => void, boolean]
        | [12, number]
        | [13]
        | [14]
        | [16, boolean]
        | [17]
    ): Float64Array | Float32Array | Uint32Array | boolean | void {
      if (args[0] === 3) {
        activePlayers.delete(owner)
        return attachment.close()
      }
      if (!attachment.active) {
        if (args[0] === 2 || args[0] === 7) return new Float64Array(0)
        if (args[0] === 11 && args[1]) return false
        return args[0] === 9 || args[0] === 12 || args[0] === 14 || args[0] === 17
          ? new Float32Array(0)
          : undefined
      }
      switch (args[0]) {
        case 0: {
          const width = uint(args[1]),
            height = uint(args[2])
          if (!width || !height)
            throw new PeachError(PeachStatus.invalid, 'world-v1 target size')
          if (canvas.width !== width) canvas.width = width
          if (canvas.height !== height) canvas.height = height
          if (!configured) {
            context.configure({
              device: resources.device,
              format: navigator.gpu.getPreferredCanvasFormat(),
              alphaMode: 'premultiplied',
            })
            configured = true
          }
          check(setTargets(owner, args[3]))
          attachment.wake()
          return
        }
        case 1:
          // a forced step during a stall consumes the deferred tick too.
          resume = undefined
          // perf: a busy iOS preview can draw before the completion message arrives.
          // ackFrame consumes the capacity wake, so always wake after setSettings.
          if (completed) ackFrame(owner, Atomics.load(completed, 0))
          withRecord(record(args[1], 6, true), (at) =>
            withRecord(record(args[2], 64), (cameras) =>
              check(setSettings(owner, at, cameras, Number(args[3]))),
            ),
          )
          attachment.wake()
          return
        case 2:
          return scratch(256 * 9 * 8, (at) =>
            new Float64Array(memory.buffer, at, getStats(owner, at)).slice(),
          )
        case 4:
          pause(owner)
          return
        case 5:
          return labels(owner, args[1])
        case 6:
          return check(setAssets(owner, args[1]))
        case 7:
          return pointers(owner)
        case 8:
          worldEvent(owner, 5)
          return
        case 9:
          return presented(owner)
        case 10:
          setDemand(owner, Number(args[1]))
          attachment.wake()
          return
        case 11:
          return Boolean(inputWake(owner, args[1], Number(args[2])))
        case 12:
          return scratch(40 * 4, (at) =>
            new Float32Array(
              memory.buffer,
              at,
              snapshot(owner, uint(args[1]), at),
            ).slice(),
          )
        case 13: {
          const count: number = assetRequests(owner, 0)
          if (!count) return
          return scratch(count * 4, (at) => {
            assetRequests(owner, at)
            return new Uint32Array(memory.buffer, at, count).slice()
          })
        }
        case 14:
          return new Float32Array(0)
        case 16:
          profileEnable?.(owner, Number(args[1]))
          return
        case 17: {
          if (!profileRead) return new Float32Array(0)
          const count: number = profileRead(owner, 0)
          if (!count) return new Float32Array(0)
          return scratch(count * 4, (at) => {
            profileRead(owner, at)
            return new Float32Array(memory.buffer, at, count).slice()
          })
        }
      }
    }
    return call satisfies NativeScene
  }

  return { create, renderer, event, browserPointer }
}
