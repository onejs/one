const enum Op {
  AddColumn,
  Column,
  Grow,
  CommitTick,
}

export interface ColumnView<T extends ArrayBufferView> {
  new (buffer: ArrayBufferLike, byteOffset?: number, length?: number): T
  readonly BYTES_PER_ELEMENT: number
}

export type WorldFeature = 0 | 1 | 2 | 3 | 4

export interface NativeWorld {
  readonly index16?: boolean
  (
    op: Op.AddColumn,
    component: number,
    field: number,
    stride: number,
    flags: number,
  ): number
  <T extends ArrayBufferView>(
    op: Op.Column,
    column: number,
    type: ColumnView<T>,
  ): ArrayBuffer | T
  (op: Op.Grow, capacity: number): void
  (op: Op.CommitTick, tick: number, dirtyRanges: Uint32Array): void
  (op: 4, id: number, asset: Uint32Array): void
  (op: 5, dt: number, commands: Uint32Array): void
  (op: 6, feature: WorldFeature): Promise<void> | void
}

declare global {
  var __peachCreateWorld: ((capacity: number) => NativeWorld) | undefined
}

export const entityComponent = 0xffffffff

export class SharedColumn {
  first = Infinity
  end = 0
  exposed = false
  source?: ArrayBufferView

  constructor(
    readonly index: number,
    readonly stride: number,
  ) {}

  mark(index: number) {
    if (index < this.first) this.first = index
    if (index >= this.end) this.end = index + 1
  }
}

export class NativeStorage {
  private rendered: SharedColumn[] = []
  private ranges = new Uint32Array(0)
  private started = false

  static create(capacity: number, create = globalThis.__peachCreateWorld) {
    const native = create?.(capacity)
    return native ? new NativeStorage(native, capacity) : undefined
  }

  private constructor(
    readonly native: NativeWorld,
    private capacity: number,
  ) {}

  add(component: number, field: number, stride: number, render: boolean) {
    const column = new SharedColumn(
      this.native(Op.AddColumn, component, field, stride, render ? 1 : 0),
      stride,
    )
    if (render) this.rendered.push(column)
    return column
  }

  view<T extends ArrayBufferView>(column: SharedColumn, type: ColumnView<T>): T {
    const view = this.native(Op.Column, column.index, type)
    return view instanceof ArrayBuffer ? new type(view) : view
  }

  grow(capacity: number) {
    this.native(Op.Grow, capacity)
    for (const column of this.rendered) {
      if (!column.source) continue
      this.copy(column, column.source, 0, this.capacity)
      column.source = undefined
    }
    this.capacity = capacity
  }

  copy(column: SharedColumn, source: ArrayBufferView, first = 0, end = this.capacity) {
    const offset = first * column.stride
    this.view(column, Uint8Array).set(
      new Uint8Array(
        source.buffer,
        source.byteOffset + offset,
        (end - first) * column.stride,
      ),
      offset,
    )
  }

  start(tick: number) {
    if (!this.started) this.commit(tick)
  }

  commit(tick: number) {
    if (this.ranges.length < this.rendered.length * 3)
      this.ranges = new Uint32Array(this.rendered.length * 3)
    let end = 0
    for (const column of this.rendered) {
      if (!column.exposed && column.first >= column.end) continue
      const first = column.exposed ? 0 : column.first
      const last = column.exposed ? this.capacity : column.end
      if (column.source) this.copy(column, column.source, first, last)
      this.ranges[end++] = column.index
      this.ranges[end++] = first
      this.ranges[end++] = last
    }
    this.native(Op.CommitTick, tick, this.ranges.subarray(0, end))
    for (const column of this.rendered) {
      column.first = Infinity
      column.end = 0
    }
    this.started = true
  }
}
