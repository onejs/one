import {
  NESTED_EVENT_BYTES,
  NESTED_RESULT_BYTES,
  nestedEvent,
  nestedReply,
  nestedRequest,
  nestedResult,
} from '@one/runtime/core/web/nested-scroll'
import {
  PeachError,
  PeachStatus,
  statusOf,
  type NestedScrollHandler,
  type NestedScrollRequest,
  type NestedScrollResult,
  type PeachNode,
} from '@one/runtime/web/coreContract'
import {
  createGestureModule as createModule,
  type GestureModule,
} from '../../../one-v3/src/platform/gesture/gestureArena'
export {
  ArenaPhase,
  GestureArena,
} from '../../../one-v3/src/platform/gesture/gestureArena'

const nestedFunctions = [
  'peach_nested_create',
  'peach_nested_destroy',
  'peach_nested_dispatch',
  'peach_nested_retire',
  'peach_nested_clear',
  'peach_nested_push',
  'peach_nested_pop',
]

const nestedArenas = new WeakMap<GestureModule, Map<number, NestedScrollArena>>()

export async function createGestureModule(wasm: BufferSource) {
  const arenas = new Map<number, NestedScrollArena>()
  const module = await createModule(wasm, nestedFunctions, (getModule) => ({
    peach_nested_parent: (index: number, node: bigint) =>
      BigInt(arenas.get(index)!.parent(Number(node))),
    peach_nested_origin: (index: number, node: bigint, pointer: number) => {
      const point = arenas.get(index)!.origin(Number(node))
      getModule().floats(pointer, 2).set([point.x, point.y])
    },
    peach_nested_invoke: (index: number, event: number, result: number) => {
      const reply = arenas
        .get(index)!
        .handler?.(nestedEvent(new DataView(getModule().memory.buffer), event))
      nestedReply(new DataView(getModule().memory.buffer), result, reply)
    },
  }))
  nestedArenas.set(module, arenas)
  return module
}

export class NestedScrollArena {
  private readonly index: number
  handler: NestedScrollHandler | null = null
  constructor(
    private readonly module: GestureModule,
    readonly parent: (node: PeachNode) => PeachNode,
    readonly origin: (node: PeachNode) => { x: number; y: number },
  ) {
    this.index = module.call('peach_nested_create')
    nestedArenas.get(module)!.set(this.index, this)
  }
  setHandler(handler: NestedScrollHandler | null) {
    this.module.call('peach_nested_clear', this.index)
    this.handler = handler
  }
  dispatch(request: NestedScrollRequest): NestedScrollResult {
    const bytes = nestedRequest(request)
    const size = NESTED_EVENT_BYTES + NESTED_RESULT_BYTES
    const pointer = this.module.call('peach_nested_push', this.index)
    if (!pointer)
      throw new PeachError(PeachStatus.noMemory, 'nested scroll allocation failed')
    try {
      new Uint8Array(this.module.memory.buffer, pointer, size).fill(0)
      new Uint8Array(this.module.memory.buffer, pointer, bytes.length).set(bytes)
      const status = this.module.call(
        'peach_nested_dispatch',
        this.index,
        pointer,
        pointer + NESTED_EVENT_BYTES,
      )
      if (status) throw new PeachError(statusOf(status), 'nested scroll dispatch failed')
      return nestedResult(
        new DataView(this.module.memory.buffer),
        pointer + NESTED_EVENT_BYTES,
      )
    } finally {
      this.module.call('peach_nested_pop', this.index)
    }
  }
  retire(node: PeachNode) {
    this.module.call('peach_nested_retire', this.index, BigInt(node))
  }
  destroy() {
    this.module.call('peach_nested_destroy', this.index)
    nestedArenas.get(this.module)!.delete(this.index)
  }
}
