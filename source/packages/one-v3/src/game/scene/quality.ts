import type { AssetMemoryStats } from '../assets'

export type Quality = {
  /** display pixel ratio clamp: fixed number or [min, max] range */
  dpr?: number | readonly [number, number]
  /** explicit internal render resolution multiplier (0.25..2.0); overrides pixelBudget */
  renderScale?: number
  /** soft cap on shaded pixels per frame when renderScale is unset */
  pixelBudget?: number
  /** lowers the render resolution, down to `min`, while drawn frames take longer than `frameMs` */
  dynamicScale?: { min: number; max?: number; frameMs: number }
  msaa?: 1 | 4
  /**
   * `'taa'` smooths edges with earlier frames. While the render resolution is below the
   * display's, it also rebuilds the image at full display resolution. Replaces `msaa`.
   */
  antialias?: 'none' | 'taa'
  shadowAtlas?: 1024 | 2048 | 4096 | 8192
  /** multiplies every Shadow.size (0.25..2.0) */
  shadowScale?: number
  maxCascades?: 1 | 2 | 3 | 4
  lightsPerCluster?: number
  effects?: 'low' | 'medium' | 'high'
  frameRate?: 'display' | 30 | 60 | 120
}

export type ResolvedQuality = {
  readonly dprMin: number
  readonly dprMax: number
  readonly renderScale: number | undefined
  readonly pixelBudget: number
  readonly dynamicScale: Quality['dynamicScale']
  readonly msaa: 1 | 4
  readonly antialias: 'none' | 'taa'
  readonly shadowAtlas: 1024 | 2048 | 4096 | 8192
  readonly shadowScale: number
  readonly maxCascades: 1 | 2 | 3 | 4
  readonly lightsPerCluster: number
  readonly effects: 'low' | 'medium' | 'high'
  readonly frameRate: 'display' | 30 | 60 | 120
}

const low: Readonly<Quality> = Object.freeze({
  dpr: [1, 1.25] as const,
  pixelBudget: 1_000_000,
  msaa: 1,
  antialias: 'none',
  shadowAtlas: 1024,
  shadowScale: 0.5,
  maxCascades: 1,
  lightsPerCluster: 16,
  effects: 'low',
  frameRate: 60,
})

const medium: Readonly<Quality> = Object.freeze({
  dpr: [1, 1.5] as const,
  pixelBudget: 1_800_000,
  msaa: 4,
  antialias: 'none',
  shadowAtlas: 2048,
  shadowScale: 0.75,
  maxCascades: 2,
  lightsPerCluster: 32,
  effects: 'medium',
  frameRate: 60,
})

const high: Readonly<Quality> = Object.freeze({
  dpr: [1, 2] as const,
  pixelBudget: 2_600_000,
  msaa: 4,
  antialias: 'none',
  shadowAtlas: 2048,
  shadowScale: 1,
  maxCascades: 3,
  lightsPerCluster: 64,
  effects: 'high',
  frameRate: 'display',
})

const ultra: Readonly<Quality> = Object.freeze({
  dpr: [1, 3] as const,
  pixelBudget: Number.MAX_SAFE_INTEGER,
  msaa: 4,
  antialias: 'none',
  shadowAtlas: 4096,
  shadowScale: 1,
  maxCascades: 4,
  lightsPerCluster: 128,
  effects: 'high',
  frameRate: 'display',
})

function forDevice(): Quality {
  const nav = typeof navigator !== 'undefined' ? navigator : undefined
  const cores = nav?.hardwareConcurrency ?? 4
  const dpr =
    typeof globalThis.devicePixelRatio === 'number' ? globalThis.devicePixelRatio : 2
  if (cores <= 4 && dpr <= 2) return { ...medium }
  return { ...high }
}

export function resolveQuality(input?: Quality): ResolvedQuality {
  const q = input ?? high
  let dprMin = 1
  let dprMax = 2
  if (typeof q.dpr === 'number') {
    dprMin = Math.max(0.25, q.dpr)
    dprMax = dprMin
  } else if (Array.isArray(q.dpr)) {
    dprMin = Math.max(0.25, q.dpr[0])
    dprMax = Math.max(dprMin, q.dpr[1])
  }
  return {
    dprMin,
    dprMax,
    renderScale:
      q.renderScale !== undefined
        ? Math.min(2, Math.max(0.25, q.renderScale))
        : undefined,
    pixelBudget: q.pixelBudget ?? 2_600_000,
    dynamicScale: q.dynamicScale,
    // each frame of 'taa' is one sample of many, and an msaa resolve would blur it
    msaa: q.antialias === 'taa' ? 1 : (q.msaa ?? 4),
    antialias: q.antialias ?? 'none',
    shadowAtlas: q.shadowAtlas ?? 2048,
    shadowScale: Math.min(2, Math.max(0.25, q.shadowScale ?? 1)),
    maxCascades: q.maxCascades ?? 3,
    lightsPerCluster: Math.min(256, Math.max(8, q.lightsPerCluster ?? 64)),
    effects: q.effects ?? 'high',
    frameRate: q.frameRate ?? 'display',
  }
}

export function computeBackingSize(
  cssWidth: number,
  cssHeight: number,
  devicePixelRatio: number,
  q: ResolvedQuality,
  dynamic = 1,
): {
  /** the canvas, and with `antialias: 'taa'` larger than what the scene renders at */
  width: number
  height: number
  scene: [width: number, height: number]
  dpr: number
  renderScale: number
} {
  const dpr = Math.min(q.dprMax, Math.max(q.dprMin, devicePixelRatio || 1))
  const rawW = Math.max(1, Math.round(cssWidth * dpr))
  const rawH = Math.max(1, Math.round(cssHeight * dpr))
  let scale = q.renderScale
  if (scale === undefined) {
    const pixels = rawW * rawH
    scale =
      pixels > q.pixelBudget && q.pixelBudget < Number.MAX_SAFE_INTEGER
        ? Math.sqrt(q.pixelBudget / pixels)
        : 1
  }
  scale *= dynamic
  const sized = (by: number): [number, number] => [
    Math.max(1, Math.round(rawW * by)),
    Math.max(1, Math.round(rawH * by)),
  ]
  const scene = sized(scale)
  const [width, height] = q.antialias === 'taa' ? sized(Math.max(1, scale)) : scene
  return {
    width,
    height,
    scene,
    dpr,
    renderScale: scale,
  }
}

export function frameSchedule(readRate: () => ResolvedQuality['frameRate']) {
  // a subframe can receive the same rAF timestamp twice. share one deadline
  // but let the simulation and renderer each consume it only once per view.
  let lastFrame = -1
  let nextFrame = 0
  let due = false
  return () => {
    let seen = -1
    return (time: number) => {
      if (time === seen) return false
      seen = time
      if (time === lastFrame) return due
      lastFrame = time
      const rate = readRate()
      const interval = rate === 'display' ? 0 : 1000 / rate
      const earliest = nextFrame - interval / 4
      due = !interval || time >= earliest
      // perf: a 90 Hz refresh can arrive a third of a frame late. resetting
      // the deadline then caps 60 fps at 45. reset only after a full miss.
      if (due) nextFrame = (time >= earliest + interval ? time : nextFrame) + interval
      return due
    }
  }
}

// follows the mean of drawn frames without the slowest, so one slow frame changes nothing. a
// median would miss a game that draws a third of its frames late. a display holds fast frames
// to its refresh, which hides spare time, so the way back up is a trial: each one that proves
// too slow makes the next wait longer. a hot phone draws the first few larger frames in time and
// then slows, so a trial passes only after three good windows. `work` is the script's share of the
// frame: only when that fills the budget is a smaller image that draws no sooner given back, for
// longer each time. otherwise the gpu is slow, and a hot phone lowers its clock as pixels go, so
// one step can look useless while the next one helps.
// perf: on a hot iphone air these rules cut late frames from 1584 to 913 over eight six-kart races.
export function dynamicScaler({
  min,
  max = 1,
  frameMs,
}: NonNullable<Quality['dynamicScale']>) {
  let scale = max
  let good = 0
  let slow = 0
  let climb = 3
  let raised: number | undefined
  let cut: { scale: number; mean: number } | undefined
  let hold: { mean: number; remaining: number } | undefined
  let patience = 4
  let trial = 0
  let frames: number[] = []
  let elapsed = 0
  let worked = 0
  return {
    get scale() {
      return scale
    },
    frame(interval: number, work: number) {
      // a pause says nothing about how fast frames draw
      if (interval > 500) {
        frames = []
        elapsed = worked = 0
        return false
      }
      // the quick frame that catches up after a late one must not hide it.
      const spent = Math.max(interval, frameMs)
      frames.push(spent)
      elapsed += spent
      worked += work
      const enough = raised === undefined || trial > 0 ? 20 : 8
      if (frames.length < 3 || (frames.length < enough && elapsed < 1000)) return false
      const mean = (elapsed - Math.max(...frames)) / (frames.length - 1)
      const scripted = worked / frames.length > frameMs * 0.75
      frames = []
      elapsed = worked = 0
      const before = scale
      if (mean > frameMs * 1.12) {
        good = 0
        if (hold) {
          if (mean < hold.mean * 1.25 && hold.remaining-- > 0) return false
          hold = undefined
        }
        if (raised !== undefined) {
          scale = raised
          raised = undefined
          climb = Math.min(climb * 2, 24)
        } else if (++slow >= 2 || (!cut && mean > frameMs * 2.5)) {
          slow = 0
          // compare the time over budget to the last step's, since only part of the work scales
          // with pixels
          if (scripted && cut && mean - frameMs > (cut.mean - frameMs) * 0.65) {
            scale = cut.scale
            hold = { mean: cut.mean, remaining: patience }
            patience = Math.min(patience * 3, 80)
            cut = undefined
          } else {
            cut = scale > min ? { scale, mean } : undefined
            scale = Math.max(min, scale * Math.max(0.6, Math.sqrt(frameMs / mean)))
          }
        }
      } else {
        slow = 0
        if (raised !== undefined) {
          if (++trial < 3) return false
          raised = undefined
          climb = 3
        }
        // try a larger image less often while still missing the frame budget.
        good += mean > frameMs * 1.05 ? 0.25 : 1
        if (good >= 3) {
          cut = hold = undefined
          patience = 4
        }
        if (scale < max && good >= climb) {
          good = 0
          raised = scale
          trial = 0
          scale = Math.min(max, scale * 1.25)
        }
      }
      return scale !== before
    },
  }
}

export const quality = Object.freeze({
  low,
  medium,
  high,
  ultra,
  forDevice,
})

export type ShadowAtlasStats = {
  readonly size: number
  readonly tilesUsed: number
  readonly lightsDropped: number
  readonly cachedSkips: number
}

export type FrameStats = {
  draws: number
  instances: number
  interval: number
  sim: number
  render: number
  timestamp: number
  renderScale: number
  dpr: number
  backingSize: [number, number]
  shadowAtlas: ShadowAtlasStats
  assets: AssetMemoryStats
}
