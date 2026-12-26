import { message, type Message, type World } from './world'

export type AssetKind =
  | 'mesh'
  | 'material'
  | 'texture'
  | 'renderTarget'
  | 'effect'
  | 'buffer'
  | 'compute'
  | 'prefab'
  | 'clip'
  | 'skeleton'
  | 'audio'
  | 'custom'

type AssetState = 'loading' | 'ready' | 'evicted' | 'failed' | 'released'

export type AssetOptions = {
  pool?: number
  fallback?: number
  label?: string
}

export type PoolBudget = {
  cpu?: number
  gpu?: number
  label?: string
}

export type AssetInfo = {
  readonly state: AssetState
  readonly cpu: number
  readonly gpu: number
  readonly uses: number
  readonly holds: number
}

type AssetEventPayload = {
  readonly id: number
  readonly state: 'ready' | 'evicted' | 'failed'
  readonly error?: string
}

type PoolStats = {
  readonly id: number
  readonly label: string
  readonly cpu: number
  readonly gpu: number
  readonly cpuBudget: number
  readonly gpuBudget: number
  readonly overBudget: boolean
}

export type AssetMemoryStats = {
  readonly cpu: number
  readonly gpu: number
  readonly overBudget: boolean
  readonly pools: readonly PoolStats[]
}

const slotMask = 0xfffff
const genShift = 20
const maxGen = 0xfff

type AssetRecord = {
  slot: number
  generation: number
  id: number
  kind: AssetKind
  pool: number
  fallback: number
  label: string
  state: AssetState
  holds: number
  owner?: AssetRecord
  owned?: Set<AssetRecord>
  uses: number
  cpu: number
  gpu: number
  lastUsedFrame: number
  releasing?: boolean
  load?: () => Promise<void>
  clearData: () => void
  retainCpu: boolean
  error?: string
  version: number
  forEachDependency?: (visit: (id: number) => void) => void
}

type PoolRecord = {
  id: number
  label: string
  cpuBudget: number
  gpuBudget: number
}

const records: (AssetRecord | undefined)[] = []
const freeIds: number[] = []
const pools: PoolRecord[] = [
  { id: 0, label: 'default', cpuBudget: Infinity, gpuBudget: Infinity },
]
// a world created during server rendering or an abandoned render never mounts a view to detach it
const attachedWorlds = new Set<WeakRef<World>>()
const worldRefs = new WeakMap<World, WeakRef<World>>()
const releasedWorlds = new FinalizationRegistry<WeakRef<World>>(detachWorld)
const changeListeners = new Set<() => void>()
const evictListeners = new Set<(record: AssetRecord) => void>()
let notifyPending = false
let sweepPending = false
let frameCounter = 0

const AssetEvent: Message<AssetEventPayload> = message<AssetEventPayload>()

function isDev() {
  return (
    typeof process === 'undefined' ||
    !process.env ||
    process.env.NODE_ENV !== 'production'
  )
}

export function scheduleNotify() {
  if (!changeListeners.size || notifyPending) return
  notifyPending = true
  queueMicrotask(() => {
    notifyPending = false
    for (const listener of changeListeners) listener()
  })
}

function emitAssetEvent(payload: AssetEventPayload) {
  for (const ref of attachedWorlds) {
    const world = ref.deref()
    if (!world) continue
    world.write(AssetEvent, payload)
    world.requestRender()
  }
}

export function attachWorldAssets(world: World) {
  let ref = worldRefs.get(world)
  if (!ref) {
    ref = new WeakRef(world)
    worldRefs.set(world, ref)
    releasedWorlds.register(world, ref)
  }
  attachedWorlds.add(ref)
  return () => detachWorld(ref)
}

function detachWorld(ref: WeakRef<World>) {
  if (attachedWorlds.delete(ref)) scheduleSweep()
}

// uses reflects the last sweep. count the current entities once for a batch of releases.
function scheduleSweep() {
  if (sweepPending) return
  sweepPending = true
  queueMicrotask(() => {
    if (sweepPending) syncAssetLifetimes()
  })
}

export function watchAssets(listener: () => void) {
  changeListeners.add(listener)
  return () => void changeListeners.delete(listener)
}

export function onAssetEvict(listener: (record: AssetRecord) => void) {
  evictListeners.add(listener)
  return () => void evictListeners.delete(listener)
}

export function pool(budget: PoolBudget = {}): number {
  const id = pools.length
  pools.push({
    id,
    label: budget.label ?? `pool-${id}`,
    cpuBudget: budget.cpu ?? Infinity,
    gpuBudget: budget.gpu ?? Infinity,
  })
  return id
}

function lookup(id: number): AssetRecord | undefined {
  if (id === 0) return undefined
  const slot = id & slotMask
  const gen = id >>> genShift
  const rec = records[slot]
  if (!rec || rec.generation !== gen) return undefined
  return rec
}

/** typed per-kind asset store backed by the unified generational table and budget pools */
export class AssetStore<T> {
  private values = new Map<number, T>()

  constructor(
    readonly kind: AssetKind,
    private measure: (data: T) => number,
    private retainCpuDefault = false,
  ) {}

  register(
    dataOrLoader: T | (() => Promise<T>),
    options: AssetOptions & {
      retainCpu?: boolean
      forEachDependency?: AssetRecord['forEachDependency']
      onDrop?: (value: T) => void
    } = {},
  ): number {
    const poolId = options.pool ?? 0
    if (!pools[poolId]) throw new RangeError(`unknown asset pool ${poolId}`)
    const previous = freeIds.pop()
    const slot = previous === undefined ? records.length : previous & slotMask
    const generation = previous === undefined ? 1 : ((previous >>> genShift) % maxGen) + 1
    const id = (slot | (generation << genShift)) >>> 0
    let loader: (() => Promise<T>) | undefined
    let cpu = 0
    if (isLoaderFn(dataOrLoader)) loader = dataOrLoader
    else {
      this.values.set(id, dataOrLoader)
      cpu = this.measure(dataOrLoader)
    }
    const record: AssetRecord = {
      slot,
      generation,
      id,
      kind: this.kind,
      pool: poolId,
      fallback: options.fallback ?? 0,
      label: options.label ?? `${this.kind}#${slot}`,
      state: loader ? 'evicted' : 'ready',
      holds: loader ? 0 : 1,
      uses: 0,
      cpu,
      gpu: 0,
      lastUsedFrame: frameCounter,
      clearData: () => {
        const value = this.values.get(id)
        this.values.delete(id)
        if (value !== undefined) options.onDrop?.(value)
      },
      retainCpu: options.retainCpu ?? this.retainCpuDefault,
      version: 1,
      forEachDependency: options.forEachDependency,
    }
    if (loader) {
      // evicting a loader keeps its handle, so two requests can finish out of order
      let latest = 0
      record.load = async () => {
        const attempt = ++latest
        const current = () => settledRecord(id)?.state === 'loading' && attempt === latest
        record.state = 'loading'
        record.error = undefined
        try {
          const value = await loader()
          if (!current()) return options.onDrop?.(value)
          record.cpu = this.measure(value)
          this.values.set(id, value)
        } catch (error) {
          if (!current()) return
          record.state = 'failed'
          record.error = error instanceof Error ? error.message : String(error)
          emitAssetEvent({ id, state: 'failed', error: record.error })
          return
        }
        record.state = 'ready'
        record.version++
        record.lastUsedFrame = frameCounter
        scheduleNotify()
        emitAssetEvent({ id, state: 'ready' })
      }
    }
    records[slot] = record
    return id
  }

  /** resolves a handle to its ready value and record (following fallback if loading/evicted) */
  resolve(id: number): { id: number; record: AssetRecord; value: T } | undefined {
    if (id === 0) return undefined
    const rec = lookup(id)
    if (!rec) {
      if (isDev()) throw new Error(`stale or invalid ${this.kind} asset id ${id}`)
      return undefined
    }
    if (rec.kind !== this.kind) {
      if (isDev()) throw new Error(`asset ${id} is ${rec.kind}, expected ${this.kind}`)
      return undefined
    }
    if (rec.state === 'ready') {
      const value = this.values.get(id)
      if (value !== undefined) return { id, record: rec, value }
    }
    if (rec.state === 'evicted') void rec.load?.()
    if (rec.fallback) return this.resolve(rec.fallback)
    return undefined
  }

  /** reads current CPU value if still resident (without fallback) */
  get(id: number): T | undefined {
    const rec = lookup(id)
    if (!rec || rec.kind !== this.kind) return undefined
    return this.values.get(id)
  }

  entries() {
    return this.values.entries()
  }
}

function isLoaderFn<T>(value: T | (() => Promise<T>)): value is () => Promise<T> {
  return typeof value === 'function'
}

const customStore = new AssetStore<unknown>('custom', () => 64, true)

// a retry or completion can arrive before the queued sweep checks for live users.
function settledRecord(id: number) {
  const rec = lookup(id)
  if (sweepPending && rec?.releasing) syncAssetLifetimes()
  return rec
}

// the owner takes the initial hold of each private data asset
export function ownAssets(owner: AssetRecord, ...ids: number[]) {
  const owned = (owner.owned ??= new Set())
  for (const id of ids) {
    const child = lookup(id)!
    child.owner = owner
    owned.add(child)
  }
}

export function hold(id: number) {
  const rec = settledRecord(id)
  if (!rec || rec.state === 'released') {
    if (isDev()) throw new Error(`Assets.hold: stale or released asset id ${id}`)
    return
  }
  if (rec.owner) hold(rec.owner.id)
  rec.holds++
  if (rec.state === 'evicted') void rec.load?.()
}

export function release(id: number): void {
  const rec = lookup(id)
  if (!rec || rec.state === 'released') return
  if (rec.holds > 0) rec.holds--
  if (rec.owner) {
    if (rec.holds) return release(rec.owner.id)
    rec.owner.owned?.delete(rec)
    rec.owner = undefined
  }
  if (rec.holds || rec.pool || rec.state === 'evicted') return
  if (!attachedWorlds.size) return evictRecord(rec)
  if (rec.load) rec.releasing = true
  scheduleSweep()
}

export function info(id: number): AssetInfo {
  const rec = lookup(id)
  if (!rec) return { state: 'released', cpu: 0, gpu: 0, uses: 0, holds: 0 }
  return {
    state: rec.state,
    cpu: rec.cpu,
    gpu: rec.gpu,
    uses: rec.uses,
    holds: rec.holds,
  }
}

export function custom<T>(
  dataOrLoader: T | (() => Promise<T>),
  options?: AssetOptions,
): number {
  return customStore.register(dataOrLoader, options)
}

export function read(id: number): unknown {
  const rec = settledRecord(id)
  if (!rec || rec.kind !== 'custom') return undefined
  if (rec.state === 'evicted') void rec.load?.()
  return customStore.get(id)
}

export function recordOf(id: number): AssetRecord | undefined {
  return lookup(id)
}

/** @internal marks an asset uploaded to GPU, updating byte accounting and dropping CPU copy if allowed */
export function markUploaded(id: number, gpuBytes: number, dropCpu = true) {
  const rec = lookup(id)
  if (!rec) return
  rec.gpu = gpuBytes
  if (dropCpu && !rec.retainCpu && rec.kind !== 'material') {
    rec.clearData()
    rec.cpu = 0
  }
}

/** @internal notifies renderers that an asset's contents mutated */
export function touchAsset(id: number) {
  const rec = lookup(id)
  if (!rec) return
  rec.version++
  scheduleNotify()
}

function evictRecord(rec: AssetRecord) {
  const wasLoader = Boolean(rec.load)
  rec.clearData()
  rec.cpu = 0
  rec.gpu = 0
  rec.state = wasLoader ? 'evicted' : 'released'
  rec.version++
  // uses are already counted, so retire the owner's assets before the next export
  if (rec.owned)
    for (const child of rec.owned) {
      child.owner = undefined
      child.holds--
      if (!child.holds && !child.uses) evictRecord(child)
    }
  for (const listener of evictListeners) listener(rec)
  emitAssetEvent({ id: rec.id, state: 'evicted' })
  if (!wasLoader) {
    records[rec.slot] = undefined
    freeIds.push(rec.id)
  }
  scheduleNotify()
}

/** @internal start all loaders the scene waits for, even without a draw request */
export function worldAssetStatus(world: World): { loading: boolean; failed?: string } {
  let loading = false
  let failed: string | undefined
  const seen = new Set<number>()
  const visit = (id: number) => {
    if (seen.has(id)) return
    seen.add(id)
    const rec = lookup(id)
    if (!rec) return
    if (rec.state === 'evicted') void rec.load?.()
    if (rec.state === 'failed') failed ??= `${rec.label}: ${rec.error}`
    else if (rec.state === 'loading') loading = true
    rec.forEachDependency?.(visit)
  }
  world.forEachReferencedAsset(visit)
  return { loading, failed }
}

/**
 * @internal counts live entity uses, triggers loaders for used assets, and enforces
 * pool budgets via LRU eviction.
 */
export function syncAssetLifetimes(): AssetMemoryStats {
  sweepPending = false
  frameCounter++
  for (const rec of records) if (rec) rec.uses = 0

  const markUse = (id: number) => {
    const rec = lookup(id)
    if (!rec || rec.state === 'released') return
    rec.uses++
    rec.lastUsedFrame = frameCounter
    if (rec.state === 'evicted') void rec.load?.()
    if (rec.fallback && rec.state !== 'ready') markUse(rec.fallback)
    rec.forEachDependency?.(markUse)
  }

  for (const ref of attachedWorlds) {
    const world = ref.deref()
    if (world) world.forEachReferencedAsset(markUse)
    else attachedWorlds.delete(ref)
  }

  for (const rec of records) {
    if (!rec || rec.pool !== 0) continue
    if (rec.state !== 'ready' && !rec.releasing) continue
    if (rec.releasing) rec.releasing = false
    if (!rec.holds && !rec.uses) evictRecord(rec)
  }

  const poolStats: PoolStats[] = []
  let totalCpu = 0
  let totalGpu = 0
  let anyOver = false

  for (const p of pools) {
    let cpu = 0
    let gpu = 0
    const evictable: AssetRecord[] = []
    for (const rec of records) {
      if (!rec || rec.pool !== p.id || rec.state !== 'ready') continue
      cpu += rec.cpu
      gpu += rec.gpu
      if (rec.holds === 0 && rec.uses === 0) evictable.push(rec)
    }
    if ((cpu > p.cpuBudget || gpu > p.gpuBudget) && evictable.length) {
      evictable.sort((a, b) => a.lastUsedFrame - b.lastUsedFrame)
      for (const rec of evictable) {
        if (cpu <= p.cpuBudget && gpu <= p.gpuBudget) break
        cpu -= rec.cpu
        gpu -= rec.gpu
        evictRecord(rec)
      }
    }
    const overBudget = cpu > p.cpuBudget || gpu > p.gpuBudget
    if (overBudget) anyOver = true
    totalCpu += cpu
    totalGpu += gpu
    poolStats.push({
      id: p.id,
      label: p.label,
      cpu,
      gpu,
      cpuBudget: p.cpuBudget,
      gpuBudget: p.gpuBudget,
      overBudget,
    })
  }

  return { cpu: totalCpu, gpu: totalGpu, overBudget: anyOver, pools: poolStats }
}

export const Assets = Object.freeze({
  pool,
  hold,
  release,
  info,
  custom,
  read,
  Event: AssetEvent,
})
