import {
  entityComponent,
  NativeStorage,
  type NativeWorld,
  type SharedColumn,
} from './nativeStorage'

export type NumericFieldKind = 'f32' | 'i32' | 'u32' | 'vec2f' | 'vec3f' | 'vec4f'
export type ExtendedFieldKind = 'enum' | 'bool' | 'entity' | 'asset'
export type FieldKind = NumericFieldKind | ExtendedFieldKind

export type NumericField<K extends NumericFieldKind = NumericFieldKind> = {
  readonly type: K
}
export type EnumField<V extends string = string> = {
  readonly type: 'enum'
  readonly variants: readonly V[]
}
export type BoolField = { readonly type: 'bool' }
export type EntityField = { readonly type: 'entity' }
export type AssetField = { readonly type: 'asset' }

export type Field =
  | NumericField
  | EnumField<string>
  | BoolField
  | EntityField
  | AssetField
export type Fields = Record<string, Field>

export function enumField<const V extends readonly [string, ...string[]]>(
  ...variants: V
): EnumField<V[number]> {
  return Object.freeze({ type: 'enum' as const, variants })
}
export const boolField: BoolField = Object.freeze({ type: 'bool' as const })
export const entityField: EntityField = Object.freeze({
  type: 'entity' as const,
})
export const assetField: AssetField = Object.freeze({ type: 'asset' as const })

type FieldValue<F extends Field> =
  F extends EnumField<infer V>
    ? V
    : F extends BoolField
      ? boolean
      : F extends { readonly type: 'vec2f' }
        ? readonly [number, number]
        : F extends { readonly type: 'vec3f' }
          ? readonly [number, number, number]
          : F extends { readonly type: 'vec4f' }
            ? readonly [number, number, number, number]
            : number

export interface Vec2 {
  x: number
  y: number
  set(x: number, y: number): void
}
export interface Vec3 {
  x: number
  y: number
  z: number
  set(x: number, y: number, z: number): void
}
export interface Vec4 {
  x: number
  y: number
  z: number
  w: number
  set(x: number, y: number, z: number, w: number): void
}

type FieldAccess<F extends Field> =
  F extends EnumField<infer V>
    ? V
    : F extends BoolField
      ? boolean
      : F extends { readonly type: 'vec2f' }
        ? Vec2
        : F extends { readonly type: 'vec3f' }
          ? Vec3
          : F extends { readonly type: 'vec4f' }
            ? Vec4
            : number

export type Values<S extends Fields> = { [K in keyof S]: FieldValue<S[K]> }
export type Init<S extends Fields> = { [K in keyof S]?: FieldValue<S[K]> }
export type Cursor<S extends Fields> = {
  -readonly [K in keyof S]: FieldAccess<S[K]>
}
type ColumnOf<F extends Field> = F extends { readonly type: 'i32' }
  ? Int32Array
  : F extends
        | { readonly type: 'u32' }
        | EnumField<string>
        | BoolField
        | EntityField
        | AssetField
    ? Uint32Array
    : Float32Array
export type Columns<S extends Fields> = { [K in keyof S]: ColumnOf<S[K]> }
type Column = Float32Array | Int32Array | Uint32Array

const widths: Record<FieldKind, number> = {
  f32: 1,
  i32: 1,
  u32: 1,
  enum: 1,
  bool: 1,
  entity: 1,
  asset: 1,
  vec2f: 2,
  vec3f: 3,
  vec4f: 4,
}

/** a component value ready to attach, from calling a component */
export type Bundle = { readonly id: number; readonly value: unknown }
export type ChildrenBundle = {
  readonly kind: 'children'
  readonly kids: readonly number[]
}
export type Spawnable =
  | Bundle
  | ChildrenBundle
  | (() => Bundle)
  | readonly Spawnable[]
  | false
  | null
  | undefined

export type ComponentInfo =
  | {
      kind: 'data'
      id: number
      name: string
      fields: Fields
      defaults: Record<string, unknown>
      render: boolean
      assetKeys: string[]
      entityKeys: string[]
    }
  | { kind: 'js'; id: number; name: string }

const registry: ComponentInfo[] = []
export const maskWords = 8
const entityLimit = 1 << 20

/** @internal component membership for a known entity slot */
export function hasComponentAt(mask: Uint32Array, index: number, id: number) {
  return (mask[index * maskWords + (id >>> 5)] & (1 << (id & 31))) !== 0
}

export interface DataComponent<S extends Fields = Fields> {
  (init?: Init<S>): Bundle
  readonly kind: 'data'
  readonly id: number
  readonly name: string
  readonly fields: S
}
export interface JsComponent<T> {
  (value: T): Bundle
  readonly kind: 'js'
  readonly id: number
  readonly name: string
  /** carries T for inference only */
  readonly type?: T
}
export type AnyComponent = {
  readonly id: number
  readonly kind: 'data' | 'js'
  readonly name: string
}
export type Without = { readonly not: number }
export type AddedFilter = { readonly added: number }
export type ChangedFilter = { readonly changed: number }
export type QueryTerm = AnyComponent | Without | AddedFilter | ChangedFilter

function register(info: (id: number) => ComponentInfo) {
  const id = registry.length
  if (id >= maskWords * 32)
    throw new Error(`one/game supports ${maskWords * 32} component types`)
  registry.push(info(id))
  return id
}

function defaultFor(field: Field): unknown {
  if (field.type === 'enum') return field.variants[0]
  if (field.type === 'bool') return false
  const width = widths[field.type]
  return width === 1 ? 0 : new Array<number>(width).fill(0)
}

function encodeScalar(field: Field, value: unknown): number {
  if (field.type === 'enum') {
    if (typeof value === 'number') return value >>> 0
    const idx = field.variants.indexOf(String(value))
    if (idx < 0)
      throw new RangeError(
        `invalid enum variant "${String(value)}"; expected ${field.variants.join(' | ')}`,
      )
    return idx
  }
  if (field.type === 'bool') return value ? 1 : 0
  return Number(value)
}

function decodeScalar(field: Field, raw: number): unknown {
  if (field.type === 'enum') return field.variants[raw] ?? field.variants[0]
  if (field.type === 'bool') return raw !== 0
  return raw
}

/** a component stored as typed columns; fields are TypeGPU or World field schemas */
export function component<S extends Fields>(
  fields: S,
  defaults?: Init<S>,
  name = 'component',
): DataComponent<S> {
  return makeComponent(fields, defaults, name, false)
}

export function renderComponent<S extends Fields>(
  fields: S,
  defaults: Init<S>,
  name: string,
): DataComponent<S> {
  return makeComponent(fields, defaults, name, true)
}

function makeComponent<S extends Fields>(
  fields: S,
  defaults: Init<S> | undefined,
  name: string,
  render: boolean,
): DataComponent<S> {
  const base: Record<string, unknown> = {}
  const assetKeys: string[] = []
  const entityKeys: string[] = []
  for (const key in fields) {
    const field = fields[key]
    base[key] = defaults?.[key] ?? defaultFor(field)
    if (field.type === 'asset') assetKeys.push(key)
    if (field.type === 'entity') entityKeys.push(key)
  }
  const id = register((id) => ({
    kind: 'data',
    id,
    name,
    fields,
    defaults: base,
    render,
    assetKeys,
    entityKeys,
  }))
  const fn = (init?: Init<S>): Bundle => ({ id, value: init })
  Object.defineProperty(fn, 'name', { value: name, configurable: true })
  return Object.assign(fn, {
    kind: 'data' as const,
    id,
    fields,
  })
}

/** a component with no data */
export function tag(name = 'tag'): DataComponent<Record<never, Field>> {
  return component({}, undefined, name)
}

/** a component holding any JavaScript value; it never reaches the GPU or the core */
export function js<T>(name = 'js'): JsComponent<T> {
  const id = register((id) => ({ kind: 'js', id, name }))
  const fn = (value: T): Bundle => ({ id, value })
  Object.defineProperty(fn, 'name', { value: name, configurable: true })
  return Object.assign(fn, { kind: 'js' as const, id })
}

export function Not(comp: AnyComponent): Without {
  return { not: comp.id }
}

export function Added(comp: AnyComponent): AddedFilter {
  return { added: comp.id }
}

export function Changed(comp: AnyComponent): ChangedFilter {
  return { changed: comp.id }
}

// resources and states

export interface Resource<T> {
  readonly kind: 'resource'
  readonly id: number
  readonly initial: T
  readonly values: WeakMap<World, { value: T }>
}
let resourceCount = 0
/** world state that is not per entity, such as coins or the current wave */
export function resource<F extends Field>(
  type: F,
  initial: FieldValue<F>,
): Resource<FieldValue<F>>
export function resource<T>(type: 'js', initial: T): Resource<T>
export function resource<T>(_type: unknown, initial: T): Resource<T> {
  return {
    kind: 'resource',
    id: resourceCount++,
    initial,
    values: new WeakMap(),
  }
}

export interface State<T extends string = string> extends Resource<T> {
  readonly isState: true
}

export function state<T extends string>(initial: T): State<T> {
  return Object.assign(resource('js', initial), { isState: true as const })
}

export function inState<T extends string>(s: State<T>, value: T): RunCondition {
  return (world) => world.get(s) === value
}

// messages, commands, events

export interface Message<T> {
  readonly kind: 'command' | 'event' | 'message'
  readonly id: number
  readonly handlers: WeakMap<World, (data: T) => void>
  readonly listeners: WeakMap<World, Set<(data: T) => void>>
  readonly buffers: WeakMap<World, T[]>
  /** @internal materializes messages from a native producer on first read */
  readonly readNative?: (world: World, written: readonly T[]) => readonly T[]
}
let messageCount = 0
function makeMessage<T>(kind: Message<T>['kind']): Message<T> {
  return {
    kind,
    id: messageCount++,
    handlers: new WeakMap(),
    listeners: new WeakMap(),
    buffers: new WeakMap(),
  }
}

/** per-tick multi-reader stream; systems read with `world.read(msg)` without consuming */
export function message<S extends Fields>(fields: S): Message<Values<S>>
export function message<T>(): Message<T>
export function message<T>(_fields?: Fields): Message<T> {
  return makeMessage('message')
}

/** input from outside the game, applied at the start of the next tick so replays are exact */
export function command<S extends Fields>(fields: S): Message<Values<S>>
export function command<T>(): Message<T>
export function command<T>(_fields?: Fields): Message<T> {
  return makeMessage('command')
}

/** something the game tells the outside world: haptics, sound, the HUD */
export function event<S extends Fields>(fields: S): Message<Values<S>>
export function event<T>(): Message<T>
export function event<T>(_fields?: Fields): Message<T> {
  return makeMessage('event')
}

// notify mounted renderers before their first draw, without queuing a game
// event for every mesh and material in a prefab.
const assetListeners = new WeakMap<World, Set<(id: number) => void>>()

export function watchAssetReferences(world: World, listen: (id: number) => void) {
  let set = assetListeners.get(world)
  if (!set) assetListeners.set(world, (set = new Set()))
  set.add(listen)
  return () => void set.delete(listen)
}

function referenceAsset(world: World, id: number) {
  const listeners = assetListeners.get(world)
  if (listeners) for (const listen of listeners) listen(id)
}

// schedules, sets, systems, plugins

export const Schedule = Object.freeze({
  Startup: 'startup',
  First: 'first',
  PreUpdate: 'preUpdate',
  FixedUpdate: 'fixedUpdate',
  Update: 'update',
  PostUpdate: 'postUpdate',
  Last: 'last',
} as const)
export type ScheduleName = (typeof Schedule)[keyof typeof Schedule]

export type SystemSet = { readonly kind: 'set'; readonly name: string }
export function set(name: string): SystemSet {
  return Object.freeze({ kind: 'set' as const, name })
}

export type RunCondition = (world: World) => boolean
export type SystemRef = System | SystemSet

export type SystemOptions = {
  schedule?: ScheduleName
  inSet?: SystemSet
  before?: SystemRef | readonly SystemRef[]
  after?: SystemRef | readonly SystemRef[]
  runIf?: RunCondition | readonly RunCondition[]
}

export interface System {
  (world: World, dt: number): void
  readonly schedule?: ScheduleName
  readonly inSet?: SystemSet
  readonly before?: readonly SystemRef[]
  readonly after?: readonly SystemRef[]
  readonly runIf?: readonly RunCondition[]
  readonly stateHook?: {
    readonly state: State<string>
    readonly value: string
    readonly phase: 'enter' | 'exit'
  }
}

function isReadonlyArray<T>(v: T | readonly T[]): v is readonly T[] {
  return Array.isArray(v)
}

function toArray<T>(v: T | readonly T[] | undefined): readonly T[] | undefined {
  if (v === undefined) return undefined
  return isReadonlyArray(v) ? v : [v]
}

function isSystemSet(ref: SystemRef): ref is SystemSet {
  return typeof ref === 'object' && ref !== null && 'kind' in ref && ref.kind === 'set'
}

export function system(
  run: (world: World, dt: number) => void,
  options?: SystemOptions,
): System {
  if (!options) return run
  const fn: (world: World, dt: number) => void = (world, dt) => run(world, dt)
  return Object.assign(fn, {
    schedule: options.schedule,
    inSet: options.inSet,
    before: toArray(options.before),
    after: toArray(options.after),
    runIf: toArray(options.runIf),
  })
}

export function onEnter<T extends string>(
  s: State<T>,
  value: T,
  run: (world: World) => void,
): System {
  const fn: (world: World, dt: number) => void = (world) => run(world)
  return Object.assign(fn, {
    schedule: Schedule.PreUpdate,
    stateHook: { state: s, value, phase: 'enter' as const },
  })
}

export function onExit<T extends string>(
  s: State<T>,
  value: T,
  run: (world: World) => void,
): System {
  const fn: (world: World, dt: number) => void = (world) => run(world)
  return Object.assign(fn, {
    schedule: Schedule.PreUpdate,
    stateHook: { state: s, value, phase: 'exit' as const },
  })
}

export type Plugin = {
  readonly kind: 'plugin'
  readonly name: string
  readonly install: (world: World) => void
  readonly requires?: readonly Plugin[]
}

export function plugin(
  name: string,
  install: (world: World) => void,
  options?: { requires?: readonly Plugin[] },
): Plugin {
  return Object.freeze({
    kind: 'plugin' as const,
    name,
    install,
    requires: options?.requires,
  })
}

export function prefab<A extends unknown[]>(make: (...args: A) => Spawnable[]) {
  return make
}

// built-in world components

export const Name = js<string>('Name')
export const Parent = renderComponent({ entity: entityField }, { entity: 0 }, 'Parent')
const StateScope = js<{ state: State<string>; value: string }>('StateScope')

export function StateScoped<T extends string>(s: State<T>, value: T): Bundle {
  return StateScope({ state: s, value })
}

export function children(...kids: number[]): ChildrenBundle {
  return { kind: 'children', kids }
}

// storage and cursors

export type DataStore = {
  kind: 'data'
  info: Extract<ComponentInfo, { kind: 'data' }>
  columns: Record<string, Column>
  columnsVersion: number
  shared?: Record<string, SharedColumn>
  previous?: Record<string, Column>
  columnAccess?: 'read' | 'write'
  columnExposed: boolean
  changeSeq: number
  dirtySlots?: number[]
  dirtyEpoch?: Uint32Array
  dirtyGen: number
  dirtyOverflow: boolean
  addedTick: Uint32Array
  changedTick: Uint32Array
}
type Store =
  | DataStore
  | {
      kind: 'js'
      values: unknown[]
      changeSeq: number
      addedTick: Uint32Array
      changedTick: Uint32Array
    }

/** @internal */
export function markDirtySlot(store: DataStore, index: number) {
  const slots = store.dirtySlots
  if (!slots || store.dirtyOverflow) return
  const epoch = store.dirtyEpoch!
  const gen = store.dirtyGen
  if (epoch[index] === gen) return
  epoch[index] = gen
  slots.push(index)
}

class VecCursor {
  private col: Column
  private shared: SharedColumn | undefined
  private ver: number
  constructor(
    private store: DataStore,
    private key: string,
    private width: number,
    private row: Row,
    private world: World,
  ) {
    this.col = store.columns[key]
    this.shared = store.shared?.[key]
    this.ver = store.columnsVersion
  }
  private sync() {
    const store = this.store
    this.col = store.columns[this.key]
    this.shared = store.shared?.[this.key]
    this.ver = store.columnsVersion
    return this.col
  }
  get x() {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    return column[this.row.index * this.width]
  }
  set x(v: number) {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    const at = this.row.index * this.width
    const prev = column[at]
    column[at] = v
    if (column[at] !== prev) this.mark()
  }
  get y() {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    return column[this.row.index * this.width + 1]
  }
  set y(v: number) {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    const at = this.row.index * this.width + 1
    const prev = column[at]
    column[at] = v
    if (column[at] !== prev) this.mark()
  }
  get z() {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    return column[this.row.index * this.width + 2]
  }
  set z(v: number) {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    const at = this.row.index * this.width + 2
    const prev = column[at]
    column[at] = v
    if (column[at] !== prev) this.mark()
  }
  get w() {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    return column[this.row.index * this.width + 3]
  }
  set w(v: number) {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    const at = this.row.index * this.width + 3
    const prev = column[at]
    column[at] = v
    if (column[at] !== prev) this.mark()
  }
  set(x: number, y: number, z = 0, w = 0) {
    const column = this.ver === this.store.columnsVersion ? this.col : this.sync()
    const at = this.row.index * this.width
    const p0 = column[at]
    const p1 = column[at + 1]
    column[at] = x
    column[at + 1] = y
    let changed = column[at] !== p0 || column[at + 1] !== p1
    if (this.width > 2) {
      const p2 = column[at + 2]
      column[at + 2] = z
      if (column[at + 2] !== p2) changed = true
      if (this.width > 3) {
        const p3 = column[at + 3]
        column[at + 3] = w
        if (column[at + 3] !== p3) changed = true
      }
    }
    if (changed) this.mark()
  }
  private mark() {
    const index = this.row.index
    const store = this.store
    store.changedTick[index] = this.world.changeEpoch
    store.changeSeq++
    markDirtySlot(store, index)
    this.shared?.mark(index)
    if (store.info.render) this.world.requestRender()
  }
}

const prototypes = new Map<number, object>()
function cursorPrototype(info: Extract<ComponentInfo, { kind: 'data' }>) {
  let proto = prototypes.get(info.id)
  if (proto) return proto
  proto = {}
  for (const key in info.fields) {
    const field = info.fields[key]
    const width = widths[field.type]
    const isFloat = field.type === 'f32'
    Object.defineProperty(
      proto,
      key,
      width === 1
        ? {
            get(this: { s: DataStore; r: Row }) {
              return decodeScalar(field, this.s.columns[key][this.r.index])
            },
            set(
              this: {
                s: DataStore
                r: Row
                w: World
              },
              v: unknown,
            ) {
              // perf: compare at column precision so steady camera and light values
              // don't mark shared rows or wake an on-demand view every frame.
              const encoded = isFloat ? Math.fround(Number(v)) : encodeScalar(field, v)
              const store = this.s
              const index = this.r.index
              const column = store.columns[key]
              const prev = column[index]
              if (prev === encoded) return
              column[index] = encoded
              store.changedTick[index] = this.w.changeEpoch
              store.changeSeq++
              markDirtySlot(store, index)
              store.shared?.[key].mark(index)
              if (store.info.render) this.w.requestRender()
              if (field.type === 'asset') {
                this.w.assetRefEpoch++
                if (!this.w.assetColumnsExposed && !this.w.dying[this.r.index])
                  this.w.adjustAssetRef(prev >>> 0, encoded >>> 0)
                if (encoded) referenceAsset(this.w, encoded)
              }
              if (info.id === Parent.id && key === 'entity') {
                this.w.syncParentLink(this.r.id, prev, encoded)
              }
            },
          }
        : {
            get(this: { v: Record<string, VecCursor> }) {
              return this.v[key]
            },
          },
    )
  }
  prototypes.set(info.id, proto)
  return proto
}

/**
 * one entity seen through a query or `world.entity`; component cursors read its
 * columns in place. Inside a system a row lasts until that system returns, then
 * the world reuses it: keep an entity's id across ticks, never its row.
 */
export class Row {
  index = 0
  id = 0
  private cursors: unknown[] = []
  constructor(private world: World) {}

  get<S extends Fields>(comp: {
    readonly kind: 'data'
    readonly id: number
    readonly fields: S
  }): Cursor<S>
  get<T>(comp: JsComponent<T>): T
  get(comp: { readonly id: number; readonly kind: 'data' | 'js' }): unknown {
    if (comp.kind === 'js') return this.world.jsValues(comp.id)[this.index]
    let cursor = this.cursors[comp.id]
    if (!cursor) {
      const store = this.world.dataStore(comp.id)
      const vectors: Record<string, VecCursor> = {}
      for (const key in store.info.fields) {
        const width = widths[store.info.fields[key].type]
        if (width > 1) vectors[key] = new VecCursor(store, key, width, this, this.world)
      }
      cursor = Object.assign(Object.create(cursorPrototype(store.info)), {
        s: store,
        r: this,
        w: this.world,
        v: vectors,
      })
      this.cursors[comp.id] = cursor
    }
    return cursor
  }

  has(comp: AnyComponent) {
    return this.world.has(this.id, comp)
  }
}

class Query {
  dense: number[] = []
  position: Int32Array
  constructor(
    readonly withIds: number[],
    readonly withoutIds: number[],
    capacity: number,
  ) {
    this.position = new Int32Array(capacity).fill(-1)
  }
  matches(mask: Uint32Array, index: number) {
    for (const id of this.withIds) if (!hasComponentAt(mask, index, id)) return false
    for (const id of this.withoutIds) if (hasComponentAt(mask, index, id)) return false
    return true
  }
  update(mask: Uint32Array, index: number) {
    const has = this.position[index] >= 0
    const should = this.matches(mask, index)
    if (should === has) return
    if (should) {
      this.position[index] = this.dense.length
      this.dense.push(index)
      return
    }
    const at = this.position[index]
    const last = this.dense.pop()!
    if (last !== index) {
      this.dense[at] = last
      this.position[last] = at
    }
    this.position[index] = -1
  }
  grow(capacity: number) {
    const next = new Int32Array(capacity).fill(-1)
    next.set(this.position)
    this.position = next
  }
}

class QueryIterator implements IterableIterator<Row> {
  private at = 0
  private end: number
  constructor(
    private world: World,
    private query: Query,
    private addedStores: readonly Store[],
    private changedStores: readonly Store[],
    private sinceEpoch: number,
  ) {
    this.end = query.dense.length
  }
  next(): IteratorResult<Row> {
    const { dense } = this.query
    while (this.at < this.end && this.at < dense.length) {
      const index = dense[this.at++]
      if (this.world.dying[index]) continue
      let ok = true
      for (const store of this.addedStores) {
        if (store.addedTick[index] < this.sinceEpoch) {
          ok = false
          break
        }
      }
      if (!ok) continue
      for (const store of this.changedStores) {
        if (store.changedTick[index] < this.sinceEpoch) {
          ok = false
          break
        }
      }
      if (!ok) continue
      return {
        done: false,
        value: this.world.row(index, this.world.idOf(index)),
      }
    }
    return { done: true, value: undefined }
  }
  [Symbol.iterator]() {
    return this
  }
}

type SetConfig = {
  before: SystemRef[]
  after: SystemRef[]
  runIf: RunCondition[]
}

export type SerializedEntity = {
  readonly components: Record<string, Record<string, unknown>>
}
export type WorldSnapshot = {
  readonly tick: number
  readonly entities: readonly SerializedEntity[]
}

export type WorldOptions = {
  seed?: number
  /** simulation ticks per second */
  tick?: number
  capacity?: number
  plugins?: readonly Plugin[]
}

export class World {
  readonly dt: number
  capacity: number
  tick = 0
  time = 0
  /** how far the display is between the last two ticks, for interpolation */
  alpha = 0
  /** game seconds per wall second */
  speed = 1
  private pausedValue = false
  /** bumps whenever a tick runs or the world changes outside one */
  version = 0
  /** monotonically increasing change-detection epoch (1-based) */
  changeEpoch = 1
  /** @internal bumped on any change to entity asset references */
  assetRefEpoch = 0
  /** @internal bumped only when an asset's live refcount transitions 0 <-> 1 */
  assetEdgeEpoch = 0
  /** @internal incremental live entity reference counts per asset id (exact while !assetColumnsExposed) */
  readonly assetRefCounts = new Map<number, number>()
  /** @internal true once any asset-bearing component column is exposed for raw writes */
  assetColumnsExposed = false
  dying: Uint8Array
  private live: Uint8Array
  private hasChild: Uint8Array
  private generation: Uint16Array
  private mask: Uint32Array
  private storage?: NativeStorage
  private sharedMask?: SharedColumn
  private sharedIds?: SharedColumn
  private entityIds?: Uint32Array
  private free: number[] = []
  private high = 0
  private stores = new Map<number, Store>()
  private assetStores: DataStore[] = []
  private jsColumns: unknown[][] = []
  private queries = new Map<string | number, Query>()
  private queriesByComponent: Query[][] = []
  private changed = new Set<number>()
  private watchers = new Map<number, Set<() => void>>()
  private commands: (() => void)[] = []
  private events: (() => void)[] = []
  private dirtyMessages: Array<() => void> = []
  private removedMap = new Map<number, number[]>()
  private addHooks = new Map<number, Set<(world: World, id: number) => void>>()
  private removeHooks = new Map<number, Set<(world: World, id: number) => void>>()
  private childLists = new Map<number, number[]>()
  private pluginsInstalled = new Set<string>()
  private schedules = new Map<ScheduleName, System[]>()
  private sortedSchedules = new Map<ScheduleName, System[]>()
  private setConfigs = new Map<string, SetConfig>()
  private stateTransitions: Array<{ state: State<string>; next: string }> = []
  private stateHooks: Array<{
    state: State<string>
    value: string
    phase: 'enter' | 'exit'
    run: (world: World, dt: number) => void
  }> = []
  private started = false
  private pending: number[] = []
  private removals: number[] = []
  private stepping = false
  private carry = 0
  private seed: number
  private interpolated: number[] = []
  private rows: Row[] = []
  private rowsUsed = 0
  private renderDirty = true
  private followUpFrame = false
  private frameRequests = new Set<() => void>()

  constructor(options: WorldOptions = {}) {
    this.dt = 1 / (options.tick ?? 60)
    this.capacity = options.capacity ?? 1024
    if (
      !Number.isInteger(this.capacity) ||
      this.capacity < 1 ||
      this.capacity > entityLimit
    )
      throw new RangeError('one/game capacity must fit in a 20-bit entity index')
    this.seed = (options.seed ?? 1) >>> 0
    this.generation = new Uint16Array(this.capacity)
    // start generation at 1 so valid entity ids are never 0 (0 = none in World.entity columns)
    this.generation.fill(1)
    this.storage = NativeStorage.create(this.capacity)
    if (this.storage) {
      this.sharedMask = this.storage.add(entityComponent, 0, maskWords * 4, true)
      this.sharedIds = this.storage.add(entityComponent, 1, 4, true)
      this.mask = this.storage.view(this.sharedMask, Uint32Array)
      this.entityIds = this.storage.view(this.sharedIds, Uint32Array)
    } else {
      this.mask = new Uint32Array(this.capacity * maskWords)
    }
    this.dying = new Uint8Array(this.capacity)
    this.live = new Uint8Array(this.capacity)
    this.hasChild = new Uint8Array(this.capacity)
    if (options.plugins) this.use(...options.plugins)
  }

  setSpeed(speed: number) {
    if (this.speed === speed) return
    this.speed = speed
    this.notifyFrameRequest()
  }

  get paused() {
    return this.pausedValue
  }

  set paused(paused: boolean) {
    if (this.pausedValue === paused) return
    this.pausedValue = paused
    this.notifyFrameRequest()
  }

  setPaused(paused: boolean) {
    this.paused = paused
  }

  /** wakes an on-demand view on the next frame */
  requestRender() {
    if (this.renderDirty) return
    this.renderDirty = true
    this.notifyFrameRequest()
  }

  /** @internal */
  watchFrameRequests(wake: () => void) {
    this.frameRequests.add(wake)
    return () => void this.frameRequests.delete(wake)
  }

  private notifyFrameRequest() {
    for (const wake of this.frameRequests) wake()
  }

  /** @internal */
  get needsFrame() {
    return (
      this.renderDirty ||
      this.followUpFrame ||
      this.commands.length > 0 ||
      this.stateTransitions.length > 0 ||
      this.dirtyMessages.length > 0
    )
  }

  /** @internal */
  consumeRenderDirty() {
    const dirty = this.renderDirty
    this.renderDirty = false
    return dirty
  }

  /** seeded uniform random in [0, 1); systems use this instead of Math.random so replays match */
  random() {
    this.seed = (this.seed + 0x6d2b79f5) >>> 0
    let t = this.seed
    t = Math.imul(t ^ (t >>> 15), t | 1)
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61)
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296
  }

  // plugins

  use(...plugins: Plugin[]): this {
    for (const p of plugins) {
      if (this.pluginsInstalled.has(p.name)) continue
      if (p.requires) this.use(...p.requires)
      this.pluginsInstalled.add(p.name)
      p.install(this)
    }
    return this
  }

  hasPlugin(name: string) {
    return this.pluginsInstalled.has(name)
  }

  // entities

  /** the number of entity slots in use, live or free; render buffers cover this range */
  get extent() {
    return this.high
  }

  /** @internal generational IDs and component masks for numeric systems */
  entityColumns() {
    const ids = this.entityIds ?? this.setEntityIds(new Uint32Array(this.capacity))
    return { ids, mask: this.mask }
  }

  private setEntityIds(ids: Uint32Array) {
    if (this.entityIds) ids.set(this.entityIds)
    else {
      for (let row = 0; row < this.high; row++) {
        if (this.live[row] && !this.dying[row]) ids[row] = this.idOf(row)
      }
    }
    this.entityIds = ids
    return ids
  }

  /** @internal */
  get nativeWorld() {
    return this.storage?.native
  }

  /** @internal */
  attachNativeWorld(create: (capacity: number) => NativeWorld) {
    if (this.storage) return this.storage.native
    const storage = NativeStorage.create(this.capacity, create)
    if (!storage) throw new Error('one/game could not allocate world storage')
    this.sharedMask = storage.add(entityComponent, 0, maskWords * 4, true)
    this.sharedIds = storage.add(entityComponent, 1, 4, true)
    const mask = storage.view(this.sharedMask, Uint32Array)
    mask.set(this.mask)
    this.mask = mask
    this.setEntityIds(storage.view(this.sharedIds, Uint32Array))
    if (this.high) {
      this.sharedMask.mark(0)
      this.sharedMask.mark(this.high - 1)
      this.sharedIds.mark(0)
      this.sharedIds.mark(this.high - 1)
    }
    for (const store of this.stores.values()) {
      if (store.kind !== 'data' || !store.info.render) continue
      const shared: Record<string, SharedColumn> = {}
      let field = 0
      for (const key in store.info.fields) {
        const kind = store.info.fields[key].type
        const column = storage.add(store.info.id, field++, widths[kind] * 4, true)
        shared[key] = column
        const source = store.columns[key]
        storage.copy(column, source)
        if (this.high) {
          column.mark(0)
          column.mark(this.high - 1)
        }
        if (store.columnAccess) {
          column.source = source
          column.exposed = store.columnAccess === 'write'
        } else {
          store.columns[key] = columnViewFor(storage, column, kind)
        }
      }
      store.shared = shared
      store.columnsVersion++
    }
    storage.start(this.version)
    this.storage = storage
    return storage.native
  }

  idOf(index: number) {
    return (index | (this.generation[index] << 20)) >>> 0
  }

  alive(id: number) {
    if (id === 0) return false
    const index = id & 0xfffff
    return (
      index < this.high &&
      this.live[index] === 1 &&
      this.generation[index] === id >>> 20 &&
      !this.dying[index]
    )
  }

  spawn(...items: Spawnable[]) {
    let index = this.free.pop()
    if (index === undefined) {
      if (this.high === this.capacity) {
        if (this.capacity === entityLimit) throw new RangeError('one/game world is full')
        this.grow(Math.min(this.capacity * 2, entityLimit))
      }
      index = this.high++
    }
    this.dying[index] = 0
    this.live[index] = 1
    const id = this.idOf(index)
    if (this.entityIds) {
      this.entityIds[index] = id
      this.sharedIds?.mark(index)
    }
    const kidsToAttach: number[] = []
    const addedIds: number[] = []
    const applyItem = (item: Spawnable) => {
      if (!item) return
      if (isReadonlyArray(item)) {
        for (const sub of item) applyItem(sub)
        return
      }
      if (typeof item === 'function') {
        const b = item()
        this.attach(index, id, b)
        addedIds.push(b.id)
        return
      }
      if (isChildrenBundle(item)) {
        for (const kid of item.kids) kidsToAttach.push(kid)
        return
      }
      this.attach(index, id, item)
      addedIds.push(item.id)
    }
    for (const item of items) applyItem(item)
    this.refresh(index)
    for (const kid of kidsToAttach) this.reparent(kid, id)
    for (const compId of addedIds) this.fireAddHooks(compId, id)
    this.touch()
    return id
  }

  /** removes the entity (and its descendants by default) at the end of the current system, or now outside a tick */
  despawn(id: number, options?: { recursive?: boolean }) {
    if (!this.alive(id)) return
    const recursive = options?.recursive ?? true
    const kids = this.childLists.get(id)
    if (kids && kids.length) {
      const snapshot = kids.slice()
      if (recursive) {
        for (const kid of snapshot) this.despawn(kid, { recursive: true })
      } else {
        for (const kid of snapshot) this.unparent(kid)
      }
    }
    const parentId = this.parent(id)
    if (parentId) this.unlinkChild(parentId, id)
    this.childLists.delete(id)
    const index = id & 0xfffff
    this.hasChild[index] = 0
    if (!this.assetColumnsExposed) {
      const stores = this.assetStores
      for (let s = 0; s < stores.length; s++) {
        const store = stores[s]!
        if (!hasComponentAt(this.mask, index, store.info.id)) continue
        const keys = store.info.assetKeys
        for (let k = 0; k < keys.length; k++) {
          const prev = store.columns[keys[k]!][index] >>> 0
          if (prev) this.adjustAssetRef(prev, 0)
        }
      }
    }
    this.dying[index] = 1
    this.assetRefEpoch++
    this.pending.push(index)
    if (!this.stepping) this.flush()
  }

  add(id: number, bundle: Bundle | (() => Bundle)) {
    if (!this.alive(id)) return
    const index = id & 0xfffff
    const b = typeof bundle === 'function' ? bundle() : bundle
    const had = hasComponentAt(this.mask, index, b.id)
    this.attach(index, id, b)
    if (!had) {
      this.refresh(index, b.id)
      this.fireAddHooks(b.id, id)
    }
    this.touch()
  }

  remove(id: number, comp: AnyComponent) {
    if (!this.alive(id)) return
    if (comp.id === Parent.id) {
      const parentId = this.parent(id)
      if (parentId) this.unlinkChild(parentId, id)
    }
    this.removals.push(id & 0xfffff, comp.id)
    if (!this.stepping) this.flush()
  }

  has(id: number, comp: AnyComponent) {
    return this.alive(id) && hasComponentAt(this.mask, id & 0xfffff, comp.id)
  }

  // hierarchy

  parent(id: number): number {
    if (!this.has(id, Parent)) return 0
    const store = this.stores.get(Parent.id)
    if (!store || store.kind !== 'data') return 0
    return store.columns.entity[id & 0xfffff] >>> 0
  }

  children(id: number): readonly number[] {
    const slot = id & 0xfffff
    if (!this.hasChild[slot]) return emptyNumbers
    return this.childLists.get(id) ?? emptyNumbers
  }

  *ancestors(id: number): IterableIterator<number> {
    let cur = this.parent(id)
    while (cur && this.alive(cur)) {
      yield cur
      cur = this.parent(cur)
    }
  }

  *descendants(id: number): IterableIterator<number> {
    const kids = this.childLists.get(id)
    if (!kids) return
    for (const kid of kids) {
      if (!this.alive(kid)) continue
      yield kid
      yield* this.descendants(kid)
    }
  }

  reparent(child: number, newParent: number) {
    if (!this.alive(child)) return
    if (newParent !== 0) {
      if (!this.alive(newParent))
        throw new Error(`cannot reparent ${child} to dead parent ${newParent}`)
      if (child === newParent) throw new Error('cannot parent an entity to itself')
      for (const anc of this.ancestors(newParent))
        if (anc === child) throw new Error('cannot create a cycle in entity hierarchy')
    }
    const oldParent = this.parent(child)
    if (oldParent === newParent) return
    if (newParent === 0) {
      this.remove(child, Parent)
      return
    }
    if (this.has(child, Parent)) {
      this.entity(child).get(Parent).entity = newParent
    } else {
      this.add(child, Parent({ entity: newParent }))
    }
  }

  unparent(child: number) {
    if (!this.has(child, Parent)) return
    this.remove(child, Parent)
  }

  /** @internal */
  adjustAssetRef(prev: number, next: number) {
    if (prev === next) return
    const counts = this.assetRefCounts
    if (prev !== 0) {
      const left = (counts.get(prev) ?? 0) - 1
      if (left <= 0) {
        counts.delete(prev)
        this.assetEdgeEpoch++
      } else {
        counts.set(prev, left)
      }
    }
    if (next !== 0) {
      const cur = counts.get(next) ?? 0
      counts.set(next, cur + 1)
      if (cur === 0) this.assetEdgeEpoch++
    }
  }

  /** @internal */
  syncParentLink(childId: number, oldParent: number, newParent: number) {
    if (oldParent) this.unlinkChild(oldParent, childId)
    if (newParent) {
      let list = this.childLists.get(newParent)
      if (!list) this.childLists.set(newParent, (list = []))
      if (!list.includes(childId)) list.push(childId)
      const slot = newParent & 0xfffff
      if (slot < this.hasChild.length) this.hasChild[slot] = 1
    }
  }

  private unlinkChild(parentId: number, childId: number) {
    const list = this.childLists.get(parentId)
    if (!list) return
    const at = list.indexOf(childId)
    if (at >= 0) list.splice(at, 1)
    if (!list.length) {
      this.childLists.delete(parentId)
      const slot = parentId & 0xfffff
      if (slot < this.hasChild.length) this.hasChild[slot] = 0
    }
  }

  /** a row for one entity; each call returns its own row, so two entities can be read at once */
  entity(id: number) {
    return this.row(id & 0xfffff, id)
  }

  /** @internal systems draw rows from a pool that empties when each returns, so a running game allocates none */
  row(index: number, id: number) {
    const row = this.stepping
      ? (this.rows[this.rowsUsed++] ??= new Row(this))
      : new Row(this)
    row.index = index
    row.id = id
    return row
  }

  find(name: string) {
    for (const row of this.query(Name))
      if (row.get(Name) === name) return this.entity(row.id)
    return undefined
  }

  // lifecycle hooks and change detection

  onAdd(comp: AnyComponent, cb: (world: World, id: number) => void) {
    let set = this.addHooks.get(comp.id)
    if (!set) this.addHooks.set(comp.id, (set = new Set()))
    set.add(cb)
    return () => void set.delete(cb)
  }

  onRemove(comp: AnyComponent, cb: (world: World, id: number) => void) {
    let set = this.removeHooks.get(comp.id)
    if (!set) this.removeHooks.set(comp.id, (set = new Set()))
    set.add(cb)
    return () => void set.delete(cb)
  }

  removed(comp: AnyComponent): readonly number[] {
    return this.removedMap.get(comp.id) ?? emptyNumbers
  }

  private fireAddHooks(componentId: number, id: number) {
    const hooks = this.addHooks.get(componentId)
    if (!hooks) return
    for (const cb of hooks) cb(this, id)
  }

  private fireRemoveHooks(componentId: number, id: number) {
    let list = this.removedMap.get(componentId)
    if (!list) this.removedMap.set(componentId, (list = []))
    list.push(id)
    const hooks = this.removeHooks.get(componentId)
    if (!hooks) return
    for (const cb of hooks) cb(this, id)
  }

  private attach(index: number, entityId: number, bundle: Bundle) {
    const info = registry[bundle.id]
    const store = this.storeOf(info)
    const alreadyHad = hasComponentAt(this.mask, index, info.id)
    if (store.kind === 'js') {
      store.values[index] = bundle.value
    } else {
      const oldParent =
        info.id === Parent.id && alreadyHad ? store.columns.entity[index] >>> 0 : 0
      const given = isRecord(bundle.value) ? bundle.value : {}
      for (const key in store.info.fields) {
        const field = store.info.fields[key]
        const width = widths[field.type]
        const value = given[key] ?? store.info.defaults[key]
        const column = store.columns[key]
        const prevAsset = field.type === 'asset' && alreadyHad ? column[index] >>> 0 : 0
        if (width === 1) column[index] = encodeScalar(field, value)
        else if (Array.isArray(value))
          for (let i = 0; i < width; i++) column[index * width + i] = value[i] ?? 0
        if (store.info.render) store.shared?.[key].mark(index)
        if (field.type === 'asset') {
          const nextAsset = column[index] >>> 0
          if (!this.assetColumnsExposed) this.adjustAssetRef(prevAsset, nextAsset)
          if (nextAsset) referenceAsset(this, nextAsset)
        }
        if (store.previous) {
          const previous = store.previous[key]
          for (let i = 0; i < width; i++)
            previous[index * width + i] = column[index * width + i]
        }
      }
      if (info.id === Parent.id) {
        this.syncParentLink(entityId, oldParent, store.columns.entity[index] >>> 0)
      }
      if (store.info.assetKeys.length) this.assetRefEpoch++
      if (store.info.render) this.requestRender()
      markDirtySlot(store, index)
    }
    if (!alreadyHad) store.addedTick[index] = this.changeEpoch
    store.changedTick[index] = this.changeEpoch
    store.changeSeq++
    this.mask[index * maskWords + (info.id >>> 5)] |= 1 << (info.id & 31)
    this.sharedMask?.mark(index)
  }

  private flush() {
    while (this.removals.length) {
      const componentId = this.removals.pop()!
      const index = this.removals.pop()!
      if (!hasComponentAt(this.mask, index, componentId)) continue
      const id = this.idOf(index)
      this.mask[index * maskWords + (componentId >>> 5)] &= ~(1 << (componentId & 31))
      this.sharedMask?.mark(index)
      const store = this.stores.get(componentId)
      if (store) {
        store.changedTick[index] = this.changeEpoch
        store.changeSeq++
        if (store.kind === 'js') store.values[index] = undefined
        else {
          markDirtySlot(store, index)
          if (store.info.assetKeys.length) {
            this.assetRefEpoch++
            if (!this.assetColumnsExposed && !this.dying[index]) {
              const keys = store.info.assetKeys
              for (let k = 0; k < keys.length; k++) {
                const prev = store.columns[keys[k]!][index] >>> 0
                if (prev) this.adjustAssetRef(prev, 0)
              }
            }
          }
          if (store.info.render) this.requestRender()
        }
      }
      this.refresh(index, componentId)
      this.fireRemoveHooks(componentId, id)
    }
    while (this.pending.length) {
      const index = this.pending.pop()!
      const id = this.idOf(index)
      const base = index * maskWords
      for (let w = 0; w < maskWords; w++) {
        let bits = this.mask[base + w]
        while (bits) {
          const lsb = bits & -bits
          const bit = 31 - Math.clz32(lsb)
          const compId = (w << 5) | bit
          const store = this.stores.get(compId)
          if (store) {
            store.changedTick[index] = this.changeEpoch
            store.changeSeq++
            if (store.kind === 'data') {
              markDirtySlot(store, index)
              if (store.info.assetKeys.length) this.assetRefEpoch++
            }
          }
          this.fireRemoveHooks(compId, id)
          bits ^= lsb
        }
      }
      this.mask.fill(0, base, base + maskWords)
      this.sharedMask?.mark(index)
      if (this.entityIds) {
        this.entityIds[index] = 0
        this.sharedIds?.mark(index)
      }
      for (const values of this.jsColumns) values[index] = undefined
      this.refresh(index)
      this.dying[index] = 0
      this.live[index] = 0
      const nextGen = (this.generation[index] + 1) & 0xfff
      this.generation[index] = nextGen === 0 ? 1 : nextGen
      this.free.push(index)
      this.requestRender()
    }
    this.touch()
  }

  private refresh(index: number, componentId?: number) {
    if (componentId === undefined) {
      for (const query of this.queries.values()) query.update(this.mask, index)
    } else {
      const queries = this.queriesByComponent[componentId]
      if (queries) for (const query of queries) query.update(this.mask, index)
    }
  }

  private grow(capacity: number) {
    this.storage?.grow(capacity)
    const generation = new Uint16Array(capacity)
    generation.fill(1)
    generation.set(this.generation)
    this.generation = generation
    if (this.storage && this.sharedMask && this.sharedIds) {
      this.mask = this.storage.view(this.sharedMask, Uint32Array)
      this.entityIds = this.storage.view(this.sharedIds, Uint32Array)
    } else {
      const mask = new Uint32Array(capacity * maskWords)
      mask.set(this.mask)
      this.mask = mask
      if (this.entityIds) this.entityIds = resize(this.entityIds, capacity)
    }
    const dying = new Uint8Array(capacity)
    dying.set(this.dying)
    this.dying = dying
    const live = new Uint8Array(capacity)
    live.set(this.live)
    this.live = live
    const hasChild = new Uint8Array(capacity)
    hasChild.set(this.hasChild)
    this.hasChild = hasChild
    for (const store of this.stores.values()) {
      const nextAdded = new Uint32Array(capacity)
      nextAdded.set(store.addedTick)
      store.addedTick = nextAdded
      const nextChanged = new Uint32Array(capacity)
      nextChanged.set(store.changedTick)
      store.changedTick = nextChanged
      if (store.kind === 'js') continue
      if (store.dirtyEpoch) {
        const nextDirty = new Uint32Array(capacity)
        nextDirty.set(store.dirtyEpoch)
        store.dirtyEpoch = nextDirty
      }
      for (const key in store.columns) {
        const kind = store.info.fields[key].type
        store.columns[key] =
          this.storage && store.shared
            ? columnViewFor(this.storage, store.shared[key], kind)
            : resize(store.columns[key], capacity * widths[kind])
        if (store.previous)
          store.previous[key] = resize(
            store.previous[key],
            capacity * widths[store.info.fields[key].type],
          )
      }
      store.columnsVersion++
    }
    for (const query of this.queries.values()) query.grow(capacity)
    this.capacity = capacity
  }

  // storage

  private storeOf(info: ComponentInfo): Store {
    let store = this.stores.get(info.id)
    if (store) return store
    if (info.kind === 'js') {
      store = {
        kind: 'js',
        values: [],
        changeSeq: 0,
        addedTick: new Uint32Array(this.capacity),
        changedTick: new Uint32Array(this.capacity),
      }
      this.jsColumns.push(store.values)
    } else {
      const columns: Record<string, Column> = {}
      const shared: Record<string, SharedColumn> | undefined = this.storage
        ? {}
        : undefined
      let field = 0
      for (const key in info.fields) {
        const kind = info.fields[key].type
        if (this.storage && shared) {
          const column = this.storage.add(info.id, field++, widths[kind] * 4, info.render)
          shared[key] = column
          columns[key] = columnViewFor(this.storage, column, kind)
        } else {
          columns[key] = columnFor(
            kind,
            new ArrayBuffer(this.capacity * widths[kind] * 4),
          )
        }
      }
      store = {
        kind: 'data',
        info,
        columns,
        columnsVersion: 1,
        shared,
        columnExposed: false,
        changeSeq: 0,
        dirtyGen: 0,
        dirtyOverflow: false,
        addedTick: new Uint32Array(this.capacity),
        changedTick: new Uint32Array(this.capacity),
      }
    }
    this.stores.set(info.id, store)
    if (store.kind === 'data' && store.info.assetKeys.length) this.assetStores.push(store)
    return store
  }

  /** @internal */
  storeState(comp: AnyComponent) {
    return this.stores.get(comp.id)
  }

  /** @internal enables per-slot dirty lists for a component store */
  trackDirty(comp: DataComponent): DataStore {
    const store = this.dataStore(comp.id)
    if (!store.dirtySlots) {
      store.dirtySlots = []
      store.dirtyEpoch = new Uint32Array(this.capacity)
      store.dirtyGen = 1
    }
    return store
  }

  /** @internal */
  dataStore(id: number): DataStore {
    const store = this.storeOf(registry[id])
    if (store.kind !== 'data')
      throw new Error(`${registry[id].name} holds JavaScript values`)
    return store
  }

  /** @internal */
  jsValues(id: number) {
    const store = this.storeOf(registry[id])
    if (store.kind !== 'js') throw new Error(`${registry[id].name} holds typed columns`)
    return store.values
  }

  /** @internal collects all active asset handles referenced by any `World.asset` column */
  forEachReferencedAsset(visit: (assetId: number) => void) {
    const stores = this.assetStores
    for (let s = 0; s < stores.length; s++) {
      const store = stores[s]!
      const dense = this.singleQuery(store.info.id).dense
      const len = dense.length
      if (!len) continue
      const keys = store.info.assetKeys
      for (let k = 0; k < keys.length; k++) {
        const col = store.columns[keys[k]!]
        for (let i = 0; i < len; i++) {
          const index = dense[i]
          if (this.dying[index]) continue
          const assetId = col[index] >>> 0
          if (assetId !== 0) visit(assetId)
        }
      }
    }
  }

  private registerQuery(key: string | number, withIds: number[], withoutIds: number[]) {
    const query = new Query(withIds, withoutIds, this.capacity)
    for (let index = 0; index < this.high; index++)
      if (this.live[index] && !this.dying[index]) query.update(this.mask, index)
    this.queries.set(key, query)
    // adding or removing a component affects both positive and negative matches.
    for (const id of new Set([...withIds, ...withoutIds]))
      (this.queriesByComponent[id] ??= []).push(query)
    return query
  }

  private singleQuery(id: number) {
    return this.queries.get(id) ?? this.registerQuery(id, [id], [])
  }

  /** the component's typed arrays, indexed by entity index times field width; no copy */
  columns<S extends Fields>(comp: DataComponent<S>, access?: 'read'): Columns<S> {
    const store = this.dataStore(comp.id)
    const { columns, info, shared } = store
    if (!isColumns(columns, comp))
      throw new Error(`${registry[comp.id].name} columns do not match its fields`)
    if (access !== 'read') {
      store.columnExposed = true
      store.changeSeq++
      if (info.assetKeys.length) {
        this.assetColumnsExposed = true
        this.assetRefEpoch++
        this.assetEdgeEpoch++
      }
      if (info.render && shared)
        for (const column of Object.values(shared)) column.exposed = true
      if (info.render) this.requestRender()
    }
    if (!this.storage && info.render)
      store.columnAccess = access === 'read' ? (store.columnAccess ?? access) : 'write'
    return columns
  }

  /** keep last tick's values of a component so renderers can blend between ticks */
  interpolate<S extends Fields>(comp: DataComponent<S>): Columns<S> {
    const store = this.dataStore(comp.id)
    if (!store.previous) {
      store.previous = {}
      for (const key in store.columns) store.previous[key] = store.columns[key].slice()
      this.interpolated.push(comp.id)
    }
    if (!isColumns(store.previous, comp))
      throw new Error(`${registry[comp.id].name} history does not match its fields`)
    return store.previous
  }

  // queries

  query(...terms: QueryTerm[]): IterableIterator<Row> {
    const baseTerms: (AnyComponent | Without)[] = []
    const addedStores: Store[] = []
    const changedStores: Store[] = []
    for (const term of terms) {
      if ('added' in term) {
        const info = registry[term.added]
        baseTerms.push({ id: info.id, kind: info.kind, name: info.name })
        addedStores.push(this.storeOf(info))
      } else if ('changed' in term) {
        const info = registry[term.changed]
        baseTerms.push({ id: info.id, kind: info.kind, name: info.name })
        changedStores.push(this.storeOf(info))
      } else {
        baseTerms.push(term)
      }
    }
    return new QueryIterator(
      this,
      this.queryFor(baseTerms),
      addedStores,
      changedStores,
      this.changeEpoch,
    )
  }

  /** entity indices matching the terms, for raw column loops */
  dense(...terms: (AnyComponent | Without)[]): readonly number[] {
    return this.queryFor(terms).dense
  }

  count(...terms: (AnyComponent | Without)[]) {
    return this.queryFor(terms).dense.length
  }

  private queryFor(terms: (AnyComponent | Without)[]) {
    if (terms.length === 1 && 'id' in terms[0]) return this.singleQuery(terms[0].id)
    if (terms.length === 2) {
      const a = terms[0]!
      const b = terms[1]!
      if ('id' in a && 'not' in b) {
        const key = -(a.id * 65536 + b.not + 1)
        return this.queries.get(key) ?? this.registerQuery(key, [a.id], [b.not])
      }
      if ('not' in a && 'id' in b) {
        const key = -(b.id * 65536 + a.not + 1)
        return this.queries.get(key) ?? this.registerQuery(key, [b.id], [a.not])
      }
      if ('id' in a && 'id' in b) {
        if (a.id === b.id) return this.singleQuery(a.id)
        const lo = a.id < b.id ? a.id : b.id
        const hi = a.id < b.id ? b.id : a.id
        const key = 65536 + lo * 65536 + hi
        return this.queries.get(key) ?? this.registerQuery(key, [lo, hi], [])
      }
    }
    const withIds: number[] = []
    const withoutIds: number[] = []
    for (const term of terms) {
      if ('not' in term) withoutIds.push(term.not)
      else if (!withIds.includes(term.id)) withIds.push(term.id)
    }
    if (withIds.length === 1 && !withoutIds.length) return this.singleQuery(withIds[0])
    withIds.sort((a, b) => a - b)
    withoutIds.sort((a, b) => a - b)
    const key = `${withIds.join(',')}|${withoutIds.join(',')}`
    return this.queries.get(key) ?? this.registerQuery(key, withIds, withoutIds)
  }

  // resources & states

  get<T>(res: Resource<T>): T {
    const slot = res.values.get(this)
    return slot ? slot.value : res.initial
  }

  set<T>(res: Resource<T>, value: T) {
    if (this.get(res) === value) return
    res.values.set(this, { value })
    this.changed.add(res.id)
    if (!this.stepping) {
      this.requestRender()
      this.notify()
    }
  }

  enter<T extends string>(s: State<T>, next: T) {
    this.stateTransitions.push({ state: s, next })
    this.notifyFrameRequest()
  }

  /** call `watch` after a tick that changed the resource */
  watch(res: Resource<unknown>, watch: () => void) {
    let set = this.watchers.get(res.id)
    if (!set) this.watchers.set(res.id, (set = new Set()))
    set.add(watch)
    return () => void set.delete(watch)
  }

  private notify() {
    if (!this.changed.size) return
    const changed = [...this.changed]
    this.changed.clear()
    for (const id of changed) for (const watch of this.watchers.get(id) ?? []) watch()
  }

  // commands, events, messages

  send<T>(cmd: Message<T>, data: T) {
    this.commands.push(() => cmd.handlers.get(this)?.(data))
    this.notifyFrameRequest()
  }

  on<T>(cmd: Message<T>, handle: (data: T) => void) {
    cmd.handlers.set(this, handle)
  }

  emit<T>(ev: Message<T>, data: T) {
    this.write(ev, data)
    this.events.push(() => {
      for (const listen of ev.listeners.get(this) ?? []) listen(data)
    })
    if (!this.stepping) this.dispatch()
  }

  listen<T>(ev: Message<T>, listen: (data: T) => void) {
    let set = ev.listeners.get(this)
    if (!set) ev.listeners.set(this, (set = new Set()))
    set.add(listen)
    return () => void set.delete(listen)
  }

  write<T>(msg: Message<T>, data: T) {
    let list = msg.buffers.get(this)
    if (!list) {
      list = []
      msg.buffers.set(this, list)
      this.dirtyMessages.push(() => {
        list!.length = 0
      })
    } else if (list.length === 0) {
      this.dirtyMessages.push(() => {
        list!.length = 0
      })
    }
    list.push(data)
    if (!this.stepping) this.notifyFrameRequest()
  }

  read<T>(msg: Message<T>): readonly T[] {
    const written = msg.buffers.get(this) ?? emptyRead
    return msg.readNative ? msg.readNative(this, written) : written
  }

  private dispatch() {
    while (this.events.length) {
      const batch = this.events
      this.events = []
      for (const deliver of batch) deliver()
    }
  }

  // schedules and systems

  systems(...list: System[]) {
    for (const sys of list) {
      if (sys.stateHook) {
        this.stateHooks.push({
          state: sys.stateHook.state,
          value: sys.stateHook.value,
          phase: sys.stateHook.phase,
          run: sys,
        })
        continue
      }
      const schedule = sys.schedule ?? Schedule.FixedUpdate
      let bucket = this.schedules.get(schedule)
      if (!bucket) this.schedules.set(schedule, (bucket = []))
      bucket.push(sys)
      this.sortedSchedules.delete(schedule)
    }
  }

  configureSet(
    schedule: ScheduleName,
    target: SystemSet,
    options: Omit<SystemOptions, 'schedule' | 'inSet'>,
  ) {
    const key = `${schedule}:${target.name}`
    let cfg = this.setConfigs.get(key)
    if (!cfg) {
      cfg = { before: [], after: [], runIf: [] }
      this.setConfigs.set(key, cfg)
    }
    if (options.before) cfg.before.push(...(toArray(options.before) ?? []))
    if (options.after) cfg.after.push(...(toArray(options.after) ?? []))
    if (options.runIf) cfg.runIf.push(...(toArray(options.runIf) ?? []))
    this.sortedSchedules.delete(schedule)
  }

  private sorted(schedule: ScheduleName): readonly System[] {
    const cached = this.sortedSchedules.get(schedule)
    if (cached) return cached
    const list = this.schedules.get(schedule)
    if (!list || !list.length) return emptySystems
    const n = list.length
    const edges: number[][] = Array.from({ length: n }, () => [])
    const indeg = new Int32Array(n)
    const bySystem = new Map<System, number>()
    const bySet = new Map<string, number[]>()
    for (let i = 0; i < n; i++) {
      bySystem.set(list[i], i)
      const s = list[i].inSet
      if (s) {
        let members = bySet.get(s.name)
        if (!members) bySet.set(s.name, (members = []))
        members.push(i)
      }
    }
    const addEdge = (from: number, to: number) => {
      if (from === to) return
      if (!edges[from].includes(to)) {
        edges[from].push(to)
        indeg[to]++
      }
    }
    const resolve = (ref: SystemRef): number[] => {
      if (isSystemSet(ref)) return bySet.get(ref.name) ?? []
      const idx = bySystem.get(ref)
      return idx === undefined ? [] : [idx]
    }
    for (let i = 0; i < n; i++) {
      const sys = list[i]
      if (sys.before)
        for (const ref of sys.before)
          for (const target of resolve(ref)) addEdge(i, target)
      if (sys.after)
        for (const ref of sys.after) for (const target of resolve(ref)) addEdge(target, i)
    }
    for (const [setName, members] of bySet) {
      const cfg = this.setConfigs.get(`${schedule}:${setName}`)
      if (!cfg) continue
      for (const ref of cfg.before)
        for (const target of resolve(ref)) for (const m of members) addEdge(m, target)
      for (const ref of cfg.after)
        for (const target of resolve(ref)) for (const m of members) addEdge(target, m)
    }
    // Kahn's topological sort preserving registration order as tie-breaker
    const ready: number[] = []
    for (let i = 0; i < n; i++) if (indeg[i] === 0) ready.push(i)
    const order: System[] = []
    while (ready.length) {
      ready.sort((a, b) => a - b)
      const u = ready.shift()!
      order.push(list[u])
      for (const v of edges[u]) {
        if (--indeg[v] === 0) ready.push(v)
      }
    }
    if (order.length !== n)
      throw new Error(`cyclic system ordering in schedule "${schedule}"`)
    this.sortedSchedules.set(schedule, order)
    return order
  }

  private runSchedule(schedule: ScheduleName, dt: number) {
    const systems = this.sorted(schedule)
    for (const sys of systems) {
      let ok = true
      if (sys.inSet) {
        const cfg = this.setConfigs.get(`${schedule}:${sys.inSet.name}`)
        if (cfg) {
          for (const cond of cfg.runIf) {
            if (!cond(this)) {
              ok = false
              break
            }
          }
        }
      }
      if (ok && sys.runIf) {
        for (const cond of sys.runIf) {
          if (!cond(this)) {
            ok = false
            break
          }
        }
      }
      if (!ok) continue
      this.rowsUsed = 0
      sys(this, dt)
      this.flush()
    }
  }

  private applyStateTransitions() {
    if (!this.stateTransitions.length) return
    const pending = this.stateTransitions
    this.stateTransitions = []
    for (const { state: s, next } of pending) {
      const prev = this.get(s)
      if (prev === next) continue
      for (const hook of this.stateHooks) {
        if (hook.state === s && hook.phase === 'exit' && hook.value === prev) {
          this.rowsUsed = 0
          hook.run(this, this.dt)
          this.flush()
        }
      }
      // despawn StateScoped entities for (s, prev)
      const toDespawn: number[] = []
      for (const row of this.query(StateScope)) {
        const scope = row.get(StateScope)
        if (scope.state === s && scope.value === prev) toDespawn.push(row.id)
      }
      for (const id of toDespawn) this.despawn(id, { recursive: true })
      this.flush()
      this.set(s, next)
      for (const hook of this.stateHooks) {
        if (hook.state === s && hook.phase === 'enter' && hook.value === next) {
          this.rowsUsed = 0
          hook.run(this, this.dt)
          this.flush()
        }
      }
    }
  }

  private applyCommands() {
    const commands = this.commands
    this.commands = []
    for (const apply of commands) {
      this.rowsUsed = 0
      apply()
      this.flush()
    }
  }

  private snapshotInterpolated() {
    for (const id of this.interpolated) {
      const store = this.dataStore(id)
      for (const key in store.columns) store.previous![key].set(store.columns[key])
    }
  }

  /** runs the Startup schedule once; called automatically before the first tick */
  start() {
    if (this.started) return
    this.started = true
    this.stepping = true
    try {
      this.runSchedule(Schedule.Startup, 0)
      this.runSchedule(Schedule.PostUpdate, 0)
    } finally {
      this.stepping = false
    }
    this.version++
    this.storage?.start(this.version)
  }

  /** run one fixed tick (headless / deterministic): Startup (once), First, PreUpdate, FixedUpdate, Update, PostUpdate, Last */
  step() {
    if (!this.started) this.start()
    this.snapshotInterpolated()
    this.stepping = true
    try {
      this.runSchedule(Schedule.First, this.dt)
      this.applyStateTransitions()
      this.applyCommands()
      this.runSchedule(Schedule.PreUpdate, this.dt)
      this.runSchedule(Schedule.FixedUpdate, this.dt)
      this.runSchedule(Schedule.Update, this.dt)
      this.runSchedule(Schedule.PostUpdate, this.dt)
      this.runSchedule(Schedule.Last, this.dt)
    } finally {
      this.stepping = false
    }
    this.finishTick()
  }

  private finishTick() {
    this.tick++
    this.time = this.tick * this.dt
    this.version++
    this.storage?.commit(this.version)
    this.dispatch()
    this.notify()
    this.clearMessages()
    this.removedMap.clear()
    this.changeEpoch++
  }

  private clearMessages() {
    if (!this.dirtyMessages.length) return
    for (const clear of this.dirtyMessages) clear()
    this.dirtyMessages.length = 0
  }

  /** advance by wall time; runs whole FixedUpdate ticks and one Update pass, leaving `alpha` for interpolation */
  advance(seconds: number) {
    this.advanceFrame(seconds, false)
  }

  /** @internal */
  advanceFrame(seconds: number, consumeDirty = true) {
    if (!this.started) this.start()
    this.storage?.start(this.version)
    const wasDirty = consumeDirty && this.consumeRenderDirty()
    this.followUpFrame = false
    const frameDt = Math.min(Math.max(seconds, 0), 0.25)
    if (this.paused) {
      this.alpha = 1
      if (wasDirty || this.needsFrame) {
        this.stepping = true
        try {
          this.runSchedule(Schedule.First, frameDt)
          this.applyStateTransitions()
          this.applyCommands()
          this.runSchedule(Schedule.PreUpdate, frameDt)
          this.runSchedule(Schedule.Update, frameDt)
          this.runSchedule(Schedule.PostUpdate, frameDt)
          this.runSchedule(Schedule.Last, frameDt)
        } finally {
          this.stepping = false
        }
        if (consumeDirty) this.renderDirty = false
        this.finishTick()
      }
      return
    }
    this.carry += frameDt * this.speed
    let ranFixed = false
    for (let steps = 0; this.carry >= this.dt && steps < 16; steps++) {
      this.carry -= this.dt
      this.snapshotInterpolated()
      this.stepping = true
      try {
        if (!ranFixed) {
          this.runSchedule(Schedule.First, this.dt)
          this.applyStateTransitions()
          this.applyCommands()
          this.runSchedule(Schedule.PreUpdate, this.dt)
        }
        this.runSchedule(Schedule.FixedUpdate, this.dt)
      } finally {
        this.stepping = false
      }
      this.tick++
      this.time = this.tick * this.dt
      ranFixed = true
    }
    if (this.carry >= this.dt) this.carry = 0
    this.alpha = this.carry / this.dt

    this.stepping = true
    try {
      if (!ranFixed) {
        this.runSchedule(Schedule.First, frameDt)
        this.applyStateTransitions()
        this.applyCommands()
        this.runSchedule(Schedule.PreUpdate, frameDt)
      }
      this.runSchedule(Schedule.Update, frameDt * this.speed)
      this.runSchedule(Schedule.PostUpdate, frameDt)
      this.runSchedule(Schedule.Last, frameDt)
    } finally {
      this.stepping = false
    }
    if (ranFixed || wasDirty || this.renderDirty) {
      this.version++
      this.storage?.commit(this.version)
      // keep on-demand systems awake without publishing this pose a second time.
      if (consumeDirty) this.followUpFrame = this.consumeRenderDirty()
    }
    this.dispatch()
    this.notify()
    this.clearMessages()
    this.removedMap.clear()
    this.changeEpoch++
  }

  /** run simulated seconds as fast as possible, for tests and agents */
  run(seconds: number) {
    const ticks = Math.round(seconds / this.dt)
    for (let i = 0; i < ticks; i++) this.step()
  }

  runUntil(done: () => boolean, { seconds = 600 } = {}) {
    const ticks = Math.round(seconds / this.dt)
    for (let i = 0; i < ticks && !done(); i++) this.step()
    return done()
  }

  // structured-cloneable snapshot & load (remaps World.entity references)

  snapshot(root?: number): WorldSnapshot {
    const ids: number[] = []
    if (root !== undefined) {
      if (this.alive(root)) {
        ids.push(root)
        for (const d of this.descendants(root)) ids.push(d)
      }
    } else {
      for (let i = 0; i < this.high; i++)
        if (this.live[i] && !this.dying[i]) ids.push(this.idOf(i))
    }
    const indexById = new Map<number, number>()
    for (let i = 0; i < ids.length; i++) indexById.set(ids[i], i + 1) // 1-based snapshot index; 0 = none

    const entities: SerializedEntity[] = ids.map((id) => ({
      components: this.inspect(id, (target) => indexById.get(target) ?? 0),
    }))
    return { tick: this.tick, entities }
  }

  /** @internal every data component of one entity by name; entity fields pass through `entity` */
  inspect(id: number, entity: (target: number) => number = (target) => target) {
    const slot = id & 0xfffff
    const components: Record<string, Record<string, unknown>> = {}
    for (const store of this.stores.values()) {
      if (store.kind !== 'data') continue
      if (!hasComponentAt(this.mask, slot, store.info.id)) continue
      const data: Record<string, unknown> = {}
      for (const key in store.info.fields) {
        const field = store.info.fields[key]
        const width = widths[field.type]
        const col = store.columns[key]
        if (field.type === 'entity') {
          const target = col[slot] >>> 0
          data[key] = target ? entity(target) : 0
        } else if (width === 1) {
          data[key] = decodeScalar(field, col[slot])
        } else {
          const arr: number[] = []
          for (let k = 0; k < width; k++) arr.push(col[slot * width + k])
          data[key] = arr
        }
      }
      components[store.info.name] = data
    }
    return components
  }

  load(snap: WorldSnapshot): number[] {
    const byName = new Map<string, Extract<ComponentInfo, { kind: 'data' }>>()
    for (const info of registry) if (info.kind === 'data') byName.set(info.name, info)
    const spawned: number[] = []
    const added: Array<[number, number]> = []
    for (let i = 0; i < snap.entities.length; i++) spawned.push(this.spawn())
    for (let i = 0; i < snap.entities.length; i++) {
      const entId = spawned[i]
      const slot = entId & 0xfffff
      const comps = snap.entities[i].components
      for (const name in comps) {
        const info = byName.get(name)
        if (!info) continue
        const raw = comps[name]
        const remapped: Record<string, unknown> = {}
        for (const key in info.fields) {
          const field = info.fields[key]
          if (field.type === 'entity') {
            const snapIdx = Number(raw[key] ?? 0)
            remapped[key] =
              snapIdx > 0 && snapIdx <= spawned.length ? spawned[snapIdx - 1] : 0
          } else {
            remapped[key] = raw[key]
          }
        }
        this.attach(slot, entId, { id: info.id, value: remapped })
        added.push([info.id, entId])
      }
      this.refresh(slot)
    }
    for (const [compId, entId] of added) this.fireAddHooks(compId, entId)
    this.touch()
    return spawned
  }

  private touch() {
    if (!this.stepping) this.version++
  }
}

const emptyNumbers: readonly number[] = Object.freeze([])
const emptyRead: readonly never[] = Object.freeze([])
const emptySystems: readonly System[] = Object.freeze([])

function isChildrenBundle(v: Bundle | ChildrenBundle): v is ChildrenBundle {
  return 'kind' in v && v.kind === 'children'
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function isColumns<S extends Fields>(
  columns: Record<string, Column>,
  comp: DataComponent<S>,
): columns is Record<string, Column> & Columns<S> {
  for (const key in comp.fields) {
    const type = comp.fields[key].type
    const column = columns[key]
    const ok =
      type === 'i32'
        ? column instanceof Int32Array
        : type === 'u32' ||
            type === 'enum' ||
            type === 'bool' ||
            type === 'entity' ||
            type === 'asset'
          ? column instanceof Uint32Array
          : column instanceof Float32Array
    if (!ok) return false
  }
  return true
}

function columnViewFor(
  storage: NativeStorage,
  column: SharedColumn,
  kind: FieldKind,
): Column {
  return kind === 'i32'
    ? storage.view(column, Int32Array)
    : kind === 'u32' ||
        kind === 'enum' ||
        kind === 'bool' ||
        kind === 'entity' ||
        kind === 'asset'
      ? storage.view(column, Uint32Array)
      : storage.view(column, Float32Array)
}

function columnFor(kind: FieldKind, buffer: ArrayBuffer): Column {
  return kind === 'i32'
    ? new Int32Array(buffer)
    : kind === 'u32' ||
        kind === 'enum' ||
        kind === 'bool' ||
        kind === 'entity' ||
        kind === 'asset'
      ? new Uint32Array(buffer)
      : new Float32Array(buffer)
}

function resize<T extends Column>(column: T, length: number): T
function resize(column: Column, length: number): Column {
  const next =
    column instanceof Int32Array
      ? new Int32Array(length)
      : column instanceof Uint32Array
        ? new Uint32Array(length)
        : new Float32Array(length)
  next.set(column)
  return next
}

export function create(options?: WorldOptions) {
  return new World(options)
}
