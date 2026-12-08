import { message, type Message, type World } from './world'

export type AssetKind =
  | 'mesh'
  | 'material'
  | 'texture'
  | 'renderTarget'
  | 'effect'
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
  uses: number
  cpu: number
  gpu: number
  lastUsedFrame: number
  loader?: () => Promise<unknown>
  measureCpu: (data: unknown) => number
  setData: (data: unknown) => void
  clearData: () => void
  retainCpu: boolean
  error?: string
  version: number
  dependencies?: () => readonly number[]
}

type PoolRecord = {
  id: number
  label: string
  cpuBudget: number
  gpuBudget: number
}

const records: AssetRecord[] = []
const freeSlots: number[] = []
const pools: PoolRecord[] = [
  { id: 0, label: 'default', cpuBudget: Infinity, gpuBudget: Infinity },
]
const attachedWorlds = new Set<World>()
const changeListeners = new Set<() => void>()
const evictListeners = new Set<(record: AssetRecord) => void>()
let notifyPending = false
let frameCounter = 0

const AssetEvent: Message<AssetEventPayload> = message<AssetEventPayload>()

function isDev() {
  return (
    typeof process === 'undefined' ||
    !process.env ||
    process.env.NODE_ENV !== 'production'
  )
}

function scheduleNotify() {
  if (!changeListeners.size || notifyPending) return
  notifyPending = true
  queueMicrotask(() => {
    notifyPending = false
    for (const listener of changeListeners) listener()
  })
}

function emitAssetEvent(payload: AssetEventPayload) {
  for (const world of attachedWorlds) {
    world.write(AssetEvent, payload)
    world.requestRender()
  }
}

export function attachWorldAssets(world: World) {
  attachedWorlds.add(world)
  return () => void attachedWorlds.delete(world)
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
      dependencies?: () => readonly number[]
      onDrop?: (value: T) => void
    } = {},
  ): number {
    const poolId = options.pool ?? 0
    if (!pools[poolId]) throw new RangeError(`unknown asset pool ${poolId}`)
    const loader = isLoaderFn(dataOrLoader) ? dataOrLoader : undefined
    let slot = freeSlots.pop()
    let generation = 1
    if (slot !== undefined) {
      const prev = records[slot]
      generation = prev ? (prev.generation + 1) & maxGen || 1 : 1
    } else {
      slot = records.length
    }
    const id = (slot | (generation << genShift)) >>> 0
    let cpu = 0
    if (!loader) {
      // dataOrLoader is T when not a function (asset data types are objects/typed arrays)
      const data = dataOrLoader
      if (isLoaderFn(data)) throw new Error('unreachable')
      this.values.set(id, data)
      cpu = this.measure(data)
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
      loader,
      measureCpu: (raw) => {
        const stored = this.values.get(id)
        return stored !== undefined ? this.measure(stored) : 0
      },
      setData: (raw) => {
        // loader returned T directly via wrapLoader below
        void raw
      },
      clearData: () => {
        const value = this.values.get(id)
        this.values.delete(id)
        if (value !== undefined) options.onDrop?.(value)
      },
      retainCpu: options.retainCpu ?? this.retainCpuDefault,
      version: 1,
      dependencies: options.dependencies,
    }
    if (loader) {
      record.loader = async () => {
        const loaded = await loader()
        this.values.set(id, loaded)
        return loaded
      }
    }
    records[slot] = record
    if (!loader) scheduleNotify()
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
    if (rec.state === 'evicted' && rec.loader) triggerLoad(rec)
    if (rec.fallback) return this.resolve(rec.fallback)
    return undefined
  }

  /** reads current CPU value if still resident (without fallback) */
  get(id: number): T | undefined {
    const rec = lookup(id)
    if (!rec || rec.kind !== this.kind) return undefined
    return this.values.get(id)
  }

  /** sets updated data in place (e.g. setMaterial) and bumps version */
  set(id: number, value: T) {
    const rec = lookup(id)
    if (!rec || rec.kind !== this.kind) return
    this.values.set(id, value)
    rec.cpu = this.measure(value)
    rec.version++
    scheduleNotify()
  }

  entries(): Array<{ id: number; record: AssetRecord; value: T | undefined }> {
    const out: Array<{ id: number; record: AssetRecord; value: T | undefined }> = []
    for (const rec of records) {
      if (rec && rec.kind === this.kind) {
        out.push({ id: rec.id, record: rec, value: this.values.get(rec.id) })
      }
    }
    return out
  }
}

function isLoaderFn<T>(value: T | (() => Promise<T>)): value is () => Promise<T> {
  return typeof value === 'function'
}

const customStore = new AssetStore<unknown>('custom', () => 64, true)

export function hold(id: number) {
  const rec = lookup(id)
  if (!rec || rec.state === 'released') {
    if (isDev()) throw new Error(`Assets.hold: stale or released asset id ${id}`)
    return
  }
  rec.holds++
  if (rec.state === 'evicted' && rec.loader) triggerLoad(rec)
}

export function release(id: number) {
  const rec = lookup(id)
  if (!rec || rec.state === 'released') return
  if (rec.holds > 0) rec.holds--
  if (rec.holds === 0 && rec.uses === 0 && rec.pool === 0) {
    evictRecord(rec)
  }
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
  const rec = lookup(id)
  if (!rec || rec.kind !== 'custom') return undefined
  if (rec.state === 'evicted' && rec.loader) triggerLoad(rec)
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

function triggerLoad(rec: AssetRecord) {
  if (!rec.loader || rec.state === 'loading' || rec.state === 'ready') return
  rec.state = 'loading'
  rec.error = undefined
  const expectedGen = rec.generation
  void rec
    .loader()
    .then((data) => {
      if (rec.generation !== expectedGen || rec.state === 'released') {
        rec.clearData()
        return
      }
      rec.cpu = rec.measureCpu(data)
      rec.state = 'ready'
      rec.version++
      rec.lastUsedFrame = frameCounter
      scheduleNotify()
      emitAssetEvent({ id: rec.id, state: 'ready' })
    })
    .catch((err: unknown) => {
      if (rec.generation !== expectedGen || rec.state === 'released') return
      rec.state = 'failed'
      rec.error = err instanceof Error ? err.message : String(err)
      emitAssetEvent({ id: rec.id, state: 'failed', error: rec.error })
    })
}

function evictRecord(rec: AssetRecord) {
  const wasLoader = Boolean(rec.loader)
  rec.clearData()
  rec.cpu = 0
  rec.gpu = 0
  rec.state = wasLoader ? 'evicted' : 'released'
  rec.version++
  for (const listener of evictListeners) listener(rec)
  emitAssetEvent({ id: rec.id, state: 'evicted' })
  if (!wasLoader) {
    rec.generation = (rec.generation + 1) & maxGen || 1
    freeSlots.push(rec.slot)
  }
  scheduleNotify()
}

/**
 * @internal whether every asset `world` reaches is loaded, and the first failure
 */
export function worldAssetStatus(world: World): { loading: boolean; failed?: string } {
  let loading = false
  let failed: string | undefined
  const seen = new Set<number>()
  const visit = (id: number) => {
    if (seen.has(id)) return
    seen.add(id)
    const rec = lookup(id)
    if (!rec) return
    if (rec.state === 'failed') failed ??= `${rec.label}: ${rec.error}`
    else if (rec.state === 'loading' || rec.state === 'evicted') loading = true
    for (const dep of rec.dependencies?.() ?? []) visit(dep)
  }
  world.forEachReferencedAsset(visit)
  return { loading, failed }
}

/**
 * @internal counts live entity uses, triggers loaders for used assets, and enforces
 * pool budgets via LRU eviction.
 */
export function syncAssetLifetimes(): AssetMemoryStats {
  frameCounter++
  for (const rec of records) if (rec) rec.uses = 0

  const markUse = (id: number) => {
    const rec = lookup(id)
    if (!rec || rec.state === 'released') return
    rec.uses++
    rec.lastUsedFrame = frameCounter
    if (rec.state === 'evicted' && rec.loader) triggerLoad(rec)
    if (rec.fallback && rec.state !== 'ready') markUse(rec.fallback)
    if (rec.dependencies) {
      for (const dep of rec.dependencies()) markUse(dep)
    }
  }

  for (const world of attachedWorlds) world.forEachReferencedAsset(markUse)

  for (const rec of records) {
    if (!rec || rec.pool !== 0) continue
    if (rec.state === 'ready' && rec.holds === 0 && rec.uses === 0) {
      evictRecord(rec)
    }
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
