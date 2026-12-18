/// <reference path="./assets.d.ts" />

import wasmUrl from './list-policy.wasm?url'
import type { ListHeights } from './listHeights'

export type ListPlan = {
  revision: number
  first: number
  end: number
  urgent: boolean
  rows: Uint32Array
}

type Call = (...args: number[]) => number

// command order matches BrowserCommand in list_policy_wasm.cpp.
const enum Command {
  Metrics,
  Pins,
  Mounted,
  Index,
  Covered,
  Plan,
  Position,
  Scroll,
  ScrollEnd,
  Frame,
  Height,
  BuildHeights,
}

type Core = {
  memory: WebAssembly.Memory
  listeners: Map<number, () => void>
  create: Call
  release: Call
  configure: Call
}

let loading: Promise<Core> | undefined

export function loadListPolicy() {
  loading ??= buildListPolicy().catch((error: unknown) => {
    loading = undefined
    throw error
  })
  return loading
}

async function buildListPolicy(): Promise<Core> {
  const channel = new MessageChannel()
  const listeners = new Map<number, () => void>()
  let frame: Call
  const imports = {
    env: {
      emscripten_notify_memory_growth() {},
      peach_browser_list_post: channel.port2.postMessage.bind(channel.port2),
      peach_browser_list_request_frame() {
        requestAnimationFrame(frame)
      },
    },
  }
  let policy: WebAssembly.WebAssemblyInstantiatedSource
  // keep the initial rows mounted while a cold policy load waits for a connection.
  for (;;) {
    if (!navigator.onLine) {
      await new Promise<void>((resolve) => {
        window.addEventListener('online', () => resolve(), { once: true })
      })
    }
    try {
      policy = await WebAssembly.instantiateStreaming(fetch(wasmUrl), imports)
      break
    } catch (error) {
      if (navigator.onLine) throw error
    }
  }
  const { exports } = policy.instance
  channel.port1.onmessage = ({ data }) => {
    if (typeof data === 'number') listeners.get(data)?.()
  }
  function isCall(value: unknown): value is Call {
    return typeof value === 'function'
  }
  function fn(name: string): Call {
    const value = exports[name]
    if (!isCall(value)) throw new Error(`missing list policy export ${name}`)
    return value
  }
  const memory = exports.memory
  if (!(memory instanceof WebAssembly.Memory))
    throw new Error('missing list policy memory')
  const configure = fn('peach_list_configure')
  frame = configure.bind(null, 0, 0, Command.Frame)
  fn('_initialize')()
  return {
    memory,
    listeners,
    create: fn('peach_list_create'),
    release: fn('peach_list_release'),
    configure,
  }
}

export class BrowserListWindow {
  private readonly handle: number
  private top = 0
  private height = 0
  private metrics?: {
    heights: ListHeights
    lead: number
    revision: number
    reportRange: boolean
  }
  private pins?: readonly number[]
  private mounted?: readonly number[] | Uint32Array

  constructor(
    private readonly core: Core,
    private readonly view: HTMLElement,
    private readonly publish: (plan: ListPlan) => void,
  ) {
    this.handle = core.create()
    core.listeners.set(this.handle, this.deliver)
    view.addEventListener('scroll', this.scroll, { passive: true })
    view.addEventListener('scrollend', this.scrollEnd, { passive: true })
  }

  configure(
    heights: ListHeights,
    pinned: readonly number[],
    mounted: readonly number[] | Uint32Array,
    lead: number,
    revision: number,
    reportRange: boolean,
    top: number,
    height: number,
  ) {
    const { core, handle } = this
    this.top = top
    this.height = height
    const previous = this.metrics
    const { estimate, count } = heights
    const reset =
      previous?.revision !== revision || previous.heights.estimate !== estimate
    if (
      reset ||
      previous.heights !== heights ||
      previous.lead !== lead ||
      previous.reportRange !== reportRange
    ) {
      const metrics = core.configure(
        handle,
        count,
        Command.Metrics,
        estimate,
        lead,
        Number(reportRange),
        Number(reset),
        revision,
      )
      if (reset) {
        const rows = new Float64Array(core.memory.buffer, metrics, count + 1)
        heights.forEachChanged(undefined, (index, height) => {
          rows[index + 1] = height
        })
        core.configure(handle, 0, Command.BuildHeights)
      } else {
        heights.forEachChanged(previous.heights, (index, height, before = estimate) => {
          if (height !== before)
            core.configure(handle, index, Command.Height, height - before)
        })
      }
      this.metrics = { heights, lead, revision, reportRange }
    }
    if (this.pins !== pinned) {
      const pins = core.configure(handle, pinned.length, Command.Pins)
      new Uint32Array(core.memory.buffer, pins, pinned.length).set(pinned)
      this.pins = pinned
    }
    this.updateMounted(mounted)
    this.samplePosition()
  }

  acknowledge(mounted: readonly number[] | Uint32Array) {
    if (this.metrics) this.updateMounted(mounted)
  }

  private updateMounted(mounted: readonly number[] | Uint32Array) {
    if (this.mounted === mounted) return
    const { core, handle } = this
    const rows = core.configure(handle, mounted.length, Command.Mounted)
    new Uint32Array(core.memory.buffer, rows, mounted.length).set(mounted)
    this.mounted = mounted
  }

  indexAt(position: number) {
    if (this.metrics) return this.core.configure(this.handle, position, Command.Index)
  }

  covered() {
    return Boolean(
      this.core.configure(
        this.handle,
        this.view.scrollTop - this.top,
        Command.Covered,
        this.height,
      ),
    )
  }

  private samplePosition() {
    const { core, handle, view, top, height } = this
    core.configure(handle, view.scrollTop, Command.Position, top, height)
  }

  coverJump() {
    this.samplePosition()
    this.deliver()
  }

  private scroll = (event: Event) =>
    this.core.configure(
      this.handle,
      this.view.scrollTop,
      Command.Scroll,
      event.timeStamp,
      performance.now(),
    )
  private scrollEnd = () => this.core.configure(this.handle, 0, Command.ScrollEnd)

  private deliver = () => {
    const pointer = this.core.configure(this.handle, 0, Command.Plan)
    if (!pointer) return
    const buffer = this.core.memory.buffer
    const [revision, first, end, urgent, count] = new Uint32Array(buffer, pointer, 5)
    const rows = new Uint32Array(buffer, pointer + 20, count).slice()
    this.publish({
      revision: revision!,
      first: first!,
      end: end!,
      urgent: Boolean(urgent),
      rows,
    })
  }

  dispose() {
    this.view.removeEventListener('scroll', this.scroll)
    this.view.removeEventListener('scrollend', this.scrollEnd)
    this.core.listeners.delete(this.handle)
    this.core.release(this.handle)
  }
}
