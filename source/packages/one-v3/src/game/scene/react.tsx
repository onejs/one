import {
  type CSSProperties,
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useReducer,
  useRef,
  useState,
  useSyncExternalStore,
} from 'react'
import {
  attachWorldAssets,
  syncAssetLifetimes,
  watchAssets,
  worldAssetStatus,
} from '../assets'
import { sceneHooks } from './input'
import {
  bindSceneCameraReader,
  type NativeScene,
  readNativePointers,
  prepareScene,
  updateSceneLabels,
  writeNativeSceneSettings,
} from './nativeScene'
import {
  computeBackingSize,
  dynamicScaler,
  resolveQuality,
  type FrameStats,
  type Quality,
} from './quality'
import { asError, Renderer } from './renderer'
import { registerProfileScene } from './sceneProfile'
import type { Message, Resource, World } from '../world'

class WorldViews {
  count = 0
  running = 0
  started = false
  wokeAt?: number
  private lastFrame = -1
  private sim = 0
  readonly players = new Set<NativeScene>()
  readonly input = new AbortController()
  readInput?: ReturnType<NonNullable<typeof sceneHooks.native>>

  // views can draw at different rates. drain all inputs before the first view steps the world.
  advance(world: World, time: number) {
    if (this.lastFrame === time) return this.sim
    const previous = this.lastFrame
    this.lastFrame = time
    for (const player of this.players) {
      readNativePointers(world, player)
      this.readInput?.(() => player(14))
    }
    const start = performance.now()
    // callback latency varies with other work on the same display frame.
    const elapsed = this.wokeAt === undefined ? time - previous : start - this.wokeAt
    this.wokeAt = undefined
    world.advanceFrame(Math.min(0.1, elapsed / 1000))
    this.sim = performance.now() - start
    return this.sim
  }
}

const mountedViews = new WeakMap<World, WorldViews>()

export type PresentMode = 'continuous' | 'on-demand'

export type ViewProps = {
  world: World
  cameras: number | readonly number[]
  quality?: Quality
  present?: PresentMode
  onFrame?: (stats: FrameStats) => void
  /** once per mount: the first presented frame with every asset the world reaches loaded and nothing the renderer requested pending */
  onReady?: () => void
  /** WebGPU missing, the renderer failing to start or losing its device, or an asset failing to load; replaces the default console error */
  onError?: (error: Error) => void
  style?: CSSProperties
}

/** presents one or more cameras of a World onto a WebGPU canvas (Web) or Peach AOT native compositor (iOS/macOS) */
export function View({
  world,
  cameras,
  quality,
  present = 'continuous',
  onFrame,
  onReady,
  onError,
  style,
}: ViewProps) {
  const canvas = useRef<HTMLCanvasElement>(null)
  const [presented, setPresented] = useState(false)
  const cameraKey = Array.isArray(cameras) ? cameras.join(',') : String(cameras)
  const nativeCameraList = useMemo(() => {
    const ids = new Uint32Array(64)
    if (cameraKey) {
      const parts = cameraKey.split(',')
      for (let i = 0; i < parts.length && i < ids.length; i++) ids[i] = Number(parts[i])
    }
    return ids
  }, [cameraKey])
  const nativeCameraListRef = useRef(nativeCameraList)
  const {
    dprMin,
    dprMax,
    renderScale,
    pixelBudget,
    dynamicScale,
    msaa,
    antialias,
    shadowAtlas,
    shadowScale,
    maxCascades,
    lightsPerCluster,
    effects,
    frameRate,
  } = resolveQuality(quality)
  const { min: scaleMin, max: scaleMax, frameMs: scaleFrameMs } = dynamicScale ?? {}
  const resolvedQuality = useMemo(
    () => ({
      dprMin,
      dprMax,
      renderScale,
      pixelBudget,
      dynamicScale:
        scaleMin === undefined || scaleFrameMs === undefined
          ? undefined
          : { min: scaleMin, max: scaleMax, frameMs: scaleFrameMs },
      msaa,
      antialias,
      shadowAtlas,
      shadowScale,
      maxCascades,
      lightsPerCluster,
      effects,
      frameRate,
    }),
    [
      dprMin,
      dprMax,
      renderScale,
      pixelBudget,
      scaleMin,
      scaleMax,
      scaleFrameMs,
      msaa,
      antialias,
      shadowAtlas,
      shadowScale,
      maxCascades,
      lightsPerCluster,
      effects,
      frameRate,
    ],
  )
  const qualityRef = useRef(resolvedQuality)
  // browser draws share the simulation deadline. an independent native
  // display link should draw capped scenes when each tick publishes settings.
  const drawOnDemand =
    present === 'on-demand' ||
    (frameRate !== 'display' && !!globalThis.__peachStartWorldRenderer)
  const latest = useRef({ onFrame, onReady, onError, present, drawOnDemand })
  const drawnRef = useRef<((interval: number) => void) | undefined>(undefined)
  const [mounts, remount] = useReducer((count: number) => count + 1, 0)
  const backingRef = useRef({
    width: 0,
    height: 0,
    scene: [0, 0] satisfies [number, number],
    logicalW: 0,
    logicalH: 0,
    dpr: 1,
    renderScale: 1,
  })

  useLayoutEffect(() => {
    latest.current = { onFrame, onReady, onError, present, drawOnDemand }
  })

  useLayoutEffect(() => {
    nativeCameraListRef.current = nativeCameraList
    qualityRef.current = resolvedQuality
    world.requestRender()
  }, [world, nativeCameraList, resolvedQuality, present, drawOnDemand])

  useLayoutEffect(() => {
    const element = canvas.current
    if (!element) return
    const scaler =
      resolvedQuality.dynamicScale && dynamicScaler(resolvedQuality.dynamicScale)
    const resize = () => {
      const cssW = element.clientWidth || globalThis.innerWidth || 1
      const cssH = element.clientHeight || globalThis.innerHeight || 1
      const hostDpr = globalThis.devicePixelRatio || 1
      const renderDpr: unknown = Reflect.get(globalThis, '__peachRenderDpr')
      const displayDpr =
        typeof renderDpr === 'number' && renderDpr > 0
          ? Math.min(hostDpr, renderDpr)
          : hostDpr
      const sized = computeBackingSize(
        cssW,
        cssH,
        displayDpr,
        qualityRef.current,
        scaler?.scale,
      )
      backingRef.current = {
        width: sized.width,
        height: sized.height,
        scene: sized.scene,
        logicalW: cssW,
        logicalH: cssH,
        dpr: sized.dpr,
        renderScale: sized.renderScale,
      }
      world.requestRender()
    }
    resize()
    drawnRef.current =
      scaler &&
      ((interval) => {
        if (scaler.frame(interval)) resize()
      })
    if (typeof ResizeObserver === 'undefined') return
    const observer = new ResizeObserver(resize)
    observer.observe(element)
    return () => observer.disconnect()
  }, [world, resolvedQuality])

  // stop ticks when the canvas leaves the tree, before its owner releases scene assets.
  useLayoutEffect(() => {
    const detachAssets = attachWorldAssets(world)
    let views = mountedViews.get(world)
    if (!views) mountedViews.set(world, (views = new WorldViews()))
    views.count++
    return () => {
      views.count--
      if (!views.count) {
        mountedViews.delete(world)
        views.input.abort()
        detachAssets()
        sceneHooks.unmount?.(world)
      }
    }
  }, [world])

  useLayoutEffect(() => {
    const element = canvas.current
    const views = mountedViews.get(world)
    if (!element || !views) return
    setPresented(false)
    let live = true
    const inputListeners = new AbortController()
    let frame: number | undefined
    let nativeScene: NativeScene | undefined
    let renderer: Renderer | undefined
    const unwatchAssets = watchAssets(() => {
      world.requestRender()
      if (nativeScene) renderer?.publishAssets(nativeScene)
    })
    let unwatchWorld: (() => void) | undefined
    let unbindCameraReader: (() => void) | undefined
    let unregisterProfile: (() => void) | undefined
    const fail = (error: Error) => {
      if (!live) return
      const report = latest.current.onError
      if (report) report(error)
      else console.error('one/game renderer failed', error)
    }
    // onReady: unsettled, then settled after a tick, then fired on a frame drawn after it
    let readiness: 'waiting' | 'settled' | 'fired' = 'waiting'

    // a subframe can receive the same rAF timestamp twice. share one deadline
    // but let the simulation and renderer each consume it only once per view.
    let lastFrame = -1
    let nextFrame = 0
    let due = false
    const frameGate = () => {
      let seen = -1
      return (time: number) => {
        if (time === seen) return false
        seen = time
        if (time === lastFrame) return due
        lastFrame = time
        const rate = qualityRef.current.frameRate
        const interval = rate === 'display' || readiness !== 'fired' ? 0 : 1000 / rate
        due = !interval || time >= nextFrame - interval / 4
        if (due)
          nextFrame = (time - nextFrame > interval / 4 ? time : nextFrame) + interval
        return due
      }
    }
    const tickDue = frameGate()
    void Promise.all([
      prepareScene(element, world, frameGate()),
      Renderer.requestDevice(),
    ])
      .then(async ([mount, device]) => {
        if (!live) return
        if (!views.started) {
          world.advance(0)
          world.consumeRenderDirty()
          views.started = true
        }
        const scene = await Renderer.create(world, device, qualityRef.current)
        if (!live) return scene.dispose()
        let player: NativeScene
        try {
          player = mount(scene, inputListeners.signal, remount)
        } catch (error) {
          scene.dispose()
          throw error
        }
        renderer = scene
        scene.onError = fail
        nativeScene = player
        unbindCameraReader = bindSceneCameraReader(world, player)
        unregisterProfile = registerProfileScene(world, player)
        views.players.add(player)
        if (!views.readInput)
          views.readInput = sceneHooks.native?.(world, views.input.signal)
        const settingsBuf = new Float32Array(6)
        let labels = new Map<number, string>()
        let applied: typeof backingRef.current | undefined
        let demand: boolean | undefined
        const pushSettings = (acknowledged: boolean) => {
          // resizing wakes the native player. apply the new targets with the pose
          // so a paused view doesn't first draw the old pose at the new size.
          const backing = backingRef.current
          if (demand !== latest.current.drawOnDemand) {
            demand = latest.current.drawOnDemand
            player(10, demand)
          }
          if (backing !== applied) {
            const { width, height, scene: size } = backing
            if (element.width !== width) element.width = width
            if (element.height !== height) element.height = height
            if (
              !applied ||
              width !== applied.width ||
              height !== applied.height ||
              size[0] !== applied.scene[0] ||
              size[1] !== applied.scene[1]
            )
              scene.publishTargets(player, width, height, size)
            applied = backing
          }
          writeNativeSceneSettings(
            settingsBuf,
            world,
            qualityRef.current.shadowScale,
            backing.logicalW,
            backing.logicalH,
          )
          player(1, settingsBuf, nativeCameraListRef.current, acknowledged)
          labels = updateSceneLabels(world, player, labels)
        }
        pushSettings(false)
        const reportFrames = (sim: number) => {
          const report = latest.current.onFrame
          const drawn = drawnRef.current
          if (report || drawn || readiness === 'settled') {
            const rows = player(2)
            if (drawn && readiness === 'fired')
              for (let i = 0; i < rows.length; i += 9) drawn(rows[i])
            if (rows.length >= 9 && readiness === 'settled') {
              readiness = 'fired'
              setPresented(true)
              latest.current.onReady?.()
            }
            if (rows.length >= 9 && report) {
              const assetStats = syncAssetLifetimes()
              const b = backingRef.current
              for (let i = 0; i < rows.length; i += 9) {
                report({
                  interval: rows[i],
                  sim,
                  render: rows[i + 1],
                  draws: rows[i + 2],
                  instances: rows[i + 3],
                  timestamp: performance.now(),
                  backingSize: [b.width, b.height],
                  renderScale: b.renderScale,
                  dpr: b.dpr,
                  shadowAtlas: {
                    size: qualityRef.current.shadowAtlas,
                    tilesUsed: rows[i + 6],
                    lightsDropped: rows[i + 7],
                    cachedSkips: rows[i + 8],
                  },
                  assets: assetStats,
                })
              }
            }
          }
        }
        const armWake = () =>
          player(
            11,
            receive,
            Boolean(latest.current.onFrame || drawnRef.current) || readiness !== 'fired',
          )
        const receive = () => {
          if (!live || frame !== undefined) return
          reportFrames(0)
          if (world.needsFrame || !armWake()) wake()
        }
        const tick = (time = performance.now()) => {
          if (!live) return
          if (!tickDue(time)) {
            frame = requestAnimationFrame(tick)
            return
          }
          // assets that land mid-tick reach systems (prefab spawns, material swaps) next advance
          const loadedBefore = readiness !== 'fired' && !worldAssetStatus(world).loading
          const sim = views.advance(world, time)
          if (!live) return
          const requested = player(13)
          if (scene.requestNativeAssets(requested)) {
            syncAssetLifetimes()
            scene.publishAssets(player)
          }
          pushSettings(true)
          reportFrames(sim)
          if (readiness !== 'fired') {
            const assets = worldAssetStatus(world)
            if (assets.failed) {
              readiness = 'fired'
              fail(new Error(`one/game asset failed to load: ${assets.failed}`))
            } else
              readiness =
                loadedBefore && !requested?.length && !assets.loading && !scene.loading
                  ? 'settled'
                  : 'waiting'
          }
          if (
            live &&
            (latest.current.present === 'on-demand' || world.paused) &&
            !world.needsFrame &&
            // synchronous asset requests leave no load completion to wake the readiness check.
            (readiness !== 'waiting' || !requested?.length) &&
            armWake()
          ) {
            views.running--
            frame = undefined
            return
          }
          frame = requestAnimationFrame(tick)
        }
        const wake = () => {
          if (!live || frame !== undefined) return
          player(11)
          if (!views.running) views.wokeAt = performance.now()
          views.running++
          frame = requestAnimationFrame(tick)
        }
        unwatchWorld = world.watchFrameRequests(wake)
        wake()
      })
      .catch((error: unknown) => fail(asError(error)))

    return () => {
      live = false
      inputListeners.abort()
      unwatchWorld?.()
      if (frame !== undefined) {
        views.running--
        cancelAnimationFrame(frame)
      }
      unwatchAssets()
      unbindCameraReader?.()
      unregisterProfile?.()
      if (nativeScene) {
        views.players.delete(nativeScene)
        nativeScene(3)
      }
      renderer?.dispose()
    }
    // only what the renderer builds in; size and shadow scale reach the live one,
    // so a dpr or render scale change keeps its picture instead of remounting
  }, [world, msaa, antialias, shadowAtlas, maxCascades, lightsPerCluster, mounts])

  return (
    <canvas
      ref={canvas}
      aria-busy={!presented}
      style={{
        display: 'block',
        width: '100%',
        height: '100%',
        touchAction: 'none',
        ...style,
      }}
    />
  )
}

/** a resource's value; re-renders only when a tick changes it */
export function useResource<T>(world: World, resource: Resource<T>): T {
  const getSnapshot = () => world.get(resource)
  return useSyncExternalStore(
    useCallback((change: () => void) => world.watch(resource, change), [world, resource]),
    getSnapshot,
    getSnapshot,
  )
}

/** call `listen` for each event the world emits, in order, after the tick that emitted it */
export function useWorldEvent<T>(
  world: World,
  event: Message<T>,
  listen: (data: T) => void,
) {
  const latest = useRef(listen)
  useLayoutEffect(() => {
    latest.current = listen
  })
  useEffect(() => world.listen(event, (data) => latest.current(data)), [world, event])
}
