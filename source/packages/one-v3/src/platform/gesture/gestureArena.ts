import { codeOf } from '@one/runtime/globals/core-status'
import { GestureState, type GestureState as State } from './codes'
import type { ArenaConfig, ArenaEvent, Rect, Touch } from './gestureContract'

export const ArenaPhase = { down: 0, move: 1, up: 2, cancel: 3 } as const
export type ArenaPhase = (typeof ArenaPhase)[keyof typeof ArenaPhase]

const functions = [
  '_initialize',
  'peach_arbitration_buffer',
  'peach_gesture_locate_buffer',
  'peach_gesture_event_buffer',
  'peach_arbitration_create',
  'peach_arbitration_destroy',
  'peach_gesture_add',
  'peach_gesture_update',
  'peach_gesture_remove',
  'peach_gesture_pointer',
  'peach_gesture_hover',
  'peach_gesture_advance',
  'peach_gesture_next_deadline',
  'peach_gesture_set_state',
]

export class GestureModule {
  readonly arenas = new Map<number, GestureArena>()
  readonly memory: WebAssembly.Memory
  private readonly calls = new Map<string, (...args: (number | bigint)[]) => number>()

  constructor(raw: WebAssembly.Exports, additionalExports: readonly string[]) {
    if (!(raw.memory instanceof WebAssembly.Memory))
      throw new Error('gesture core exports no memory')
    this.memory = raw.memory
    for (const name of [...functions, ...additionalExports]) {
      const fn = raw[name]
      if (typeof fn !== 'function') throw new Error(`gesture core exports no ${name}`)
      this.calls.set(name, (...args) => Number(fn(...args)))
    }
    this.call('_initialize')
  }

  call(name: string, ...args: (number | bigint)[]): number {
    return this.calls.get(name)!(...args)
  }
  floats(address: number, length: number) {
    return new Float64Array(this.memory.buffer, address, length)
  }
  write(values: readonly number[]) {
    const address = this.call('peach_arbitration_buffer', values.length)
    this.floats(address, values.length).set(values)
  }

  locate(index: number, tag: number, x: number, y: number) {
    const rect = this.arenas.get(index)!.frame(tag)
    if (!rect) return 0
    const address = this.call('peach_gesture_locate_buffer')
    this.floats(address, 12).set([
      x - rect.left,
      y - rect.top,
      rect.width,
      rect.height,
      0,
      NaN,
      NaN,
      NaN,
      NaN,
      NaN,
      NaN,
      +rect.scroll,
    ])
    return 1
  }

  publish(index: number) {
    const event = this.floats(this.call('peach_gesture_event_buffer'), 23)
    const state = codeOf(GestureState, event[1]!)
    const old = codeOf(GestureState, event[2]!)
    if (state === undefined || old === undefined)
      throw new Error('unknown core gesture state')
    this.arenas.get(index)!.emit({
      tag: event[0]!,
      state,
      old,
      pointers: event[3]!,
      x: event[4]!,
      y: event[5]!,
      absX: event[6]!,
      absY: event[7]!,
      duration: event[8]!,
      translationX: event[9]!,
      translationY: event[10]!,
      velocityX: event[11]!,
      velocityY: event[12]!,
      scale: event[13]!,
      rotation: event[14]!,
      focalX: event[15]!,
      focalY: event[16]!,
      pointerInside: event[20] === 1,
      time: event[21]!,
      wheel: event[22] === 1,
    })
  }
}

export async function createGestureModule(
  wasm: BufferSource,
  additionalExports: readonly string[] = [],
  additionalImports?: (getModule: () => GestureModule) => WebAssembly.ModuleImports,
): Promise<GestureModule> {
  let module: GestureModule
  const compiled = await WebAssembly.compile(wasm)
  const instance = await WebAssembly.instantiate(compiled, {
    env: {
      peach_gesture_locate: (index: number, tag: number, x: number, y: number) =>
        module.locate(index, tag, x, y),
      peach_gesture_event: (index: number) => module.publish(index),
      peach_gesture_scroll_axes: (index: number, tag: number) =>
        module.arenas.get(index)!.scrollAxes(tag),
      peach_arbitration_callback() {
        throw new Error('gesture core emitted an unowned event')
      },
      emscripten_notify_memory_growth() {},
      ...additionalImports?.(() => module),
    },
  })
  module = new GestureModule(instance.exports, additionalExports)
  return module
}

function encode(c: ArenaConfig): number[] {
  const list = (values: readonly number[]) => [values.length, ...values]
  return [
    c.kind,
    +c.enabled,
    +c.outside,
    c.slop ? 1 : 0,
    ...(c.slop ?? [NaN, NaN, NaN, NaN, NaN, NaN]),
    c.cancelsTouches ? 1 : 2,
    0,
    0,
    c.taps,
    c.maxDuration,
    c.maxDelay,
    c.maxDist,
    c.maxDx,
    c.maxDy,
    c.minPointers,
    c.minDuration,
    c.pressDist,
    c.pointers,
    c.maxPointers,
    c.minDist,
    c.minVelocity,
    c.minVelocityX,
    c.minVelocityY,
    c.afterLongPress,
    ...c.activeX,
    ...c.activeY,
    ...c.failX,
    ...c.failY,
    +c.averageTouches,
    +c.manual,
    c.direction,
    +c.activateOnStart,
    +c.staysWhenOutside,
    +c.uiControl,
    +c.disallowInterruption,
    +c.yieldsToContinuous,
    ...list(c.requireToFail),
    ...list(c.simultaneousWith),
    ...list(c.blocks),
    c.groups.length,
    ...c.groups.flatMap((group) => [
      group.kind,
      group.members.length,
      ...group.members.flatMap(list),
    ]),
    +(c.wheel ?? false),
    c.wheelSmoothingMs ?? 0,
  ]
}

export class GestureArena {
  protected readonly index: number
  constructor(
    protected readonly module: GestureModule,
    readonly frame: (tag: number) => Rect | null,
    readonly emit: (event: ArenaEvent) => void,
    readonly scrollAxes: (tag: number) => number,
  ) {
    this.index = module.call('peach_arbitration_create')
    module.arenas.set(this.index, this)
  }

  private config(name: string, tag: number, config: ArenaConfig) {
    const values = encode(config)
    this.module.write(values)
    this.module.call(name, this.index, tag, values.length)
  }
  add(tag: number, config: ArenaConfig) {
    this.config('peach_gesture_add', tag, config)
  }
  update(tag: number, config: ArenaConfig) {
    this.config('peach_gesture_update', tag, config)
  }
  remove(tag: number) {
    this.module.call('peach_gesture_remove', this.index, tag)
  }
  pointer(
    path: number[],
    phase: ArenaPhase,
    changed: Touch,
    touches: Touch[],
    time: number,
  ) {
    const values = [
      changed.x,
      changed.y,
      changed.id,
      changed.x,
      changed.y,
      touches.length,
      ...touches.flatMap((touch) => [touch.id, touch.x, touch.y]),
      path.length,
      ...path,
    ]
    this.module.write(values)
    this.module.call('peach_gesture_pointer', this.index, phase, time, values.length)
  }
  hover(pointer: number, path: number[], x: number, y: number, time: number) {
    this.module.write(path)
    this.module.call('peach_gesture_hover', this.index, pointer, x, y, time, path.length)
  }
  setState(tag: number, state: State, pointers = -1) {
    this.module.call('peach_gesture_set_state', this.index, tag, state, pointers)
  }
  nextDeadline() {
    return this.module.call('peach_gesture_next_deadline', this.index)
  }
  advance(time: number) {
    this.module.call('peach_gesture_advance', this.index, time)
  }
  destroy() {
    this.module.call('peach_arbitration_destroy', this.index)
    this.module.arenas.delete(this.index)
  }
}
