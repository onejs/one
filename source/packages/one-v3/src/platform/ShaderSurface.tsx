import {
  createContext,
  useCallback,
  use,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type CSSProperties,
  type ReactNode,
  type RefObject,
} from 'react'
import {
  reactive,
  shaderProgram,
  type ShaderLiveContent,
  type ShaderSampling,
  type ShaderUniforms,
  type ShaderValue,
} from './shaderContract'
import type { Value } from './valueContract'

export type ShaderProps = {
  source: string
  uniforms?: ShaderUniforms
  animated?: boolean
  className?: string
  style?: CSSProperties
  fallback?: ReactNode
}

export type ShaderEffectProps = ShaderProps & {
  backdrop?: RefObject<HTMLCanvasElement | null>
  // with children the shader draws them: sample_content(uv) reads them, and they are
  // hidden while the effect shows. without children it samples what is behind it.
  children?: ReactNode
  // a One value turns the effect on natively the frame it is non-zero
  active?: boolean | Value<number>
  // keeps the children's copy and the shader ready, so the first frame costs nothing
  prepare?: boolean
  // points the effect may draw beyond its children on every side
  overflow?: number
}

type ShaderEffectContent = Pick<
  ShaderEffectProps,
  'children' | 'active' | 'prepare' | 'overflow'
>

export type ShaderRenderer = {
  draw(data: Float32Array): void
  dispose(): void
  setAnimated?(animated: boolean): void
  // native hosts read bound values and keep time themselves, so no script runs per frame
  bind?(offset: number, value: ShaderValue | null, components: number): void
  effect?(
    content: HTMLElement,
    prepare: boolean,
    active: boolean | 'auto' | ShaderValue,
  ): void
}

export type ShaderMount = (
  element: HTMLCanvasElement,
  wgsl: string,
  byteLength: number,
  signal: AbortSignal,
) => ShaderRenderer | Promise<ShaderRenderer | null> | null

export type ShaderRasterMount = (
  element: HTMLImageElement,
  wgsl: string,
  byteLength: number,
  signal: AbortSignal,
) => Promise<ShaderRenderer | null>

export const ShaderRasterContext = createContext<ShaderRasterMount | null>(null)
export const shaderRasterScheme = 'one-shader:'

// like a css filter, the effect is a stacking context, so every descendant draws inside it
const contentStyle: CSSProperties = { position: 'relative', zIndex: 0, flexGrow: 1 }

const canvasStyle: CSSProperties = {
  position: 'absolute',
  inset: 0,
  width: '100%',
  height: '100%',
  pointerEvents: 'none',
}

export function ShaderSurface({
  source,
  uniforms,
  animated,
  className,
  style,
  fallback,
  sampling,
  effect,
  nativeValues = false,
  nativeTimeOnly = false,
  nativeLayout = false,
  liveContent = false,
  mount,
}: ShaderProps & {
  sampling: ShaderSampling
  effect?: ShaderEffectContent
  nativeValues?: boolean
  nativeTimeOnly?: boolean
  nativeLayout?: boolean
  liveContent?: ShaderLiveContent
  mount: ShaderMount
}) {
  const samplesBackdrop = sampling !== 'none'
  const root = useRef<HTMLDivElement>(null)
  const content = useRef<HTMLDivElement>(null)
  const canvas = useRef<HTMLCanvasElement>(null)
  const image = useRef<HTMLImageElement>(null)
  const shaderId = useId()
  const raster = use(ShaderRasterContext)
  const renderer = useRef<ShaderRenderer | null>(null)
  const isAnimated = useRef(false)
  const redraw = useRef<() => void>(null)
  const clock = useRef<number>(null)
  const pointerUV = useRef({ x: -1, y: -1 })
  const [ready, setReady] = useState(false)
  const hasFallback = fallback != null
  const hasFallbackRef = useRef(hasFallback)
  useLayoutEffect(() => {
    hasFallbackRef.current = hasFallback
  }, [hasFallback])
  const program = useMemo(
    () => shaderProgram(source, uniforms, sampling, liveContent),
    [source, uniforms, sampling, liveContent],
  )
  const prepare = !!effect?.prepare
  const active = effect?.active ?? (liveContent ? 'auto' : false)
  const effectState = useRef<{ prepare: boolean; active: typeof active }>({
    prepare,
    active,
  })
  const readsPointer = useMemo(() => /\bpointer\b/.test(source), [source])
  const current = useRef(program)
  // native hosts read bound values and the effect state themselves
  const bind = useCallback(() => {
    const mounted = renderer.current
    if (!mounted) return
    if (mounted.bind)
      for (const field of current.current.fields)
        mounted.bind(
          field.offset,
          reactive(field.input) ? field.input : null,
          field.components,
        )
    if (mounted.effect && content.current)
      mounted.effect(
        content.current,
        effectState.current.prepare,
        effectState.current.active,
      )
  }, [])
  const { wgsl, data } = program
  const nativeClock =
    nativeValues ||
    (nativeTimeOnly && !program.fields.some((field) => reactive(field.input)))
  const hostAnimated = !!animated && (!nativeTimeOnly || nativeClock)
  const nativeSize =
    nativeLayout && !raster && !readsPointer && (hostAnimated || !/\btime\b/.test(source))

  useLayoutEffect(() => {
    const canvasTarget = canvas.current
    const imageTarget = image.current
    const lifetime = new AbortController()
    let settled = false
    // skip state updates when no fallback is rendered or ready is already false.
    if (hasFallbackRef.current) setReady((prev) => (prev ? false : prev))
    void Promise.resolve()
      .then(() => {
        if (lifetime.signal.aborted) return null
        if (raster)
          return imageTarget && !samplesBackdrop
            ? raster(imageTarget, wgsl, data.byteLength, lifetime.signal)
            : null
        return canvasTarget
          ? mount(canvasTarget, wgsl, data.byteLength, lifetime.signal)
          : null
      })
      .then(
        (mounted) => {
          settled = true
          if (!mounted) return
          if (lifetime.signal.aborted) return mounted.dispose()
          renderer.current = mounted
          mounted.setAnimated?.(isAnimated.current)
          bind()
          if (hasFallbackRef.current) setReady(true)
          redraw.current?.()
        },
        (error: unknown) => {
          settled = true
          if (!lifetime.signal.aborted) console.error('One shader could not start', error)
        },
      )
    return () => {
      if (!settled) lifetime.abort()
      renderer.current?.dispose()
      renderer.current = null
    }
  }, [mount, raster, sampling, wgsl, data.byteLength])

  useLayoutEffect(() => {
    effectState.current = { prepare, active }
    if (content.current) renderer.current?.effect?.(content.current, prepare, active)
  }, [prepare, active])

  useLayoutEffect(() => {
    isAnimated.current = hostAnimated
    renderer.current?.setAnimated?.(hostAnimated)
  }, [hostAnimated])

  useLayoutEffect(() => {
    const element = root.current
    if (!element) return
    let frame: number | undefined
    let width = 0
    let height = 0
    const hostResolution = nativeLayout && !raster
    const draw = (now?: number) => {
      const { data, sample } = current.current
      if (!renderer.current) return false
      if (now !== undefined) {
        if (!hostResolution) {
          const scale = globalThis.devicePixelRatio || 1
          data[0] = Math.round(width * scale)
          data[1] = Math.round(height * scale)
          if (!data[0] || !data[1]) return false
        }
        if (clock.current === null) clock.current = now
        data[2] = pointerUV.current.x
        data[3] = pointerUV.current.y
        data[4] = (now - clock.current) / 1000
      }
      sample()
      renderer.current.draw(data)
      return true
    }
    if (nativeSize) {
      redraw.current = draw
      draw()
      return () => {
        redraw.current = null
      }
    }
    const invalidate = () => {
      if (frame !== undefined) return
      frame = requestAnimationFrame((now) => {
        frame = undefined
        // a native host keeps the clock itself
        if (draw(now) && animated && !nativeClock) invalidate()
      })
    }
    let bounds: IntersectionObserver | undefined
    let input: HTMLElement | null = null
    let pointer: ((event: Event) => void) | undefined
    let leave: (() => void) | undefined
    if (readsPointer) {
      let sample: PointerEvent | undefined
      bounds = new IntersectionObserver(([entry]) => {
        bounds?.unobserve(element)
        if (!entry || !sample) return
        const rect = entry.boundingClientRect
        const x = (sample.clientX - rect.left) / rect.width
        const y = (sample.clientY - rect.top) / rect.height
        pointerUV.current =
          x >= 0 && x <= 1 && y >= 0 && y <= 1 ? { x, y } : { x: -1, y: -1 }
        sample = undefined
        invalidate()
      })
      pointer = (event: Event) => {
        if (!(event instanceof PointerEvent)) return
        sample = event
        bounds?.observe(element)
      }
      leave = () => {
        sample = undefined
        pointerUV.current = { x: -1, y: -1 }
        invalidate()
      }
      input = samplesBackdrop ? element.parentElement : element
      input?.addEventListener('pointermove', pointer, true)
      input?.addEventListener('pointerdown', pointer, true)
      input?.addEventListener('pointerleave', leave)
      input?.addEventListener('pointercancel', leave)
    }
    const observer = hostResolution
      ? undefined
      : new ResizeObserver(([entry]) => {
          if (!entry) return
          width = entry.contentRect.width
          height = entry.contentRect.height
          invalidate()
        })
    observer?.observe(element)
    redraw.current = invalidate
    invalidate()
    return () => {
      if (frame !== undefined) cancelAnimationFrame(frame)
      redraw.current = null
      observer?.disconnect()
      bounds?.disconnect()
      if (input && pointer && leave) {
        input.removeEventListener('pointermove', pointer, true)
        input.removeEventListener('pointerdown', pointer, true)
        input.removeEventListener('pointerleave', leave)
        input.removeEventListener('pointercancel', leave)
      }
    }
  }, [
    animated,
    readsPointer,
    samplesBackdrop,
    nativeClock,
    nativeSize,
    nativeLayout,
    raster,
  ])

  useLayoutEffect(() => {
    current.current = program
    bind()
    redraw.current?.()
    // a native host reads bound values each frame itself
    if (nativeValues) return
    return program.subscribe(() => redraw.current?.())
  }, [program, nativeValues, bind])

  const overflow = effect?.overflow ?? 0

  return (
    <div
      className={className}
      ref={root}
      style={{
        position: 'relative',
        // the children fill a sized effect, or size it themselves
        ...(effect && { display: 'flex', flexDirection: 'column' }),
        ...style,
        ...(samplesBackdrop && !effect && { pointerEvents: 'none' }),
      }}
    >
      {!ready && fallback}
      {effect ? (
        <div ref={content} style={contentStyle}>
          {effect.children}
        </div>
      ) : null}
      {effect ? (
        <div
          style={{
            position: 'absolute',
            top: -overflow,
            left: -overflow,
            right: -overflow,
            bottom: -overflow,
            pointerEvents: 'none',
          }}
        >
          <canvas aria-hidden ref={canvas} style={canvasStyle} />
        </div>
      ) : raster ? (
        <img
          aria-hidden
          alt=""
          ref={image}
          src={shaderRasterScheme + shaderId}
          style={{ ...canvasStyle, objectFit: 'fill' }}
        />
      ) : (
        <canvas aria-hidden ref={canvas} style={canvasStyle} />
      )}
    </div>
  )
}
