import './edgeFade.web.css'
import {
  useLayoutEffect,
  useRef,
  useState,
  type CSSProperties,
  type ReactNode,
} from 'react'
import { viewAttributes } from '../viewAttributes'
import { VIEW_BASE, domStyle } from '../web/DomView'
import { sampleCurve } from './curves'
import {
  resolveEdges,
  resolveRadius,
  type ResolvedEdge,
  type ResolvedEdgeFade,
} from './normalize'
import type { ColorValue } from '../../style/nativeStyleTypes'
import type { EdgeFadeProps } from './types'

// the web draws every mode with css gradients sampled from the same curves
// the native tables use, so a curve reads the same on every platform. mask
// mode intersects one mask-image gradient per edge and overlay mode paints a
// color strip per edge. each edge's depth is a --one-fade-<edge> length: its
// size, or over a scroll view the depth of content hidden past it, which the
// scroller's scroll timeline moves. it renders plain divs and
// never touches react-native, so no web bundle pulls react-native-web in.

type EdgeName = 'top' | 'bottom' | 'left' | 'right'

const EDGES: EdgeName[] = ['top', 'bottom', 'left', 'right']

const DIRECTIONS: Record<EdgeName, string> = {
  top: 'to bottom',
  bottom: 'to top',
  left: 'to right',
  right: 'to left',
}

// outer-to-inner stops across the fade depth, in px. `paint(visible)` maps
// the curve's visibility (1 inner, 0 outer) to the stop's paint.
function edgeMask(name: EdgeName, edge: ResolvedEdge) {
  const alphas = sampleCurve(edge.curve)
  const last = alphas.length - 1
  const depth = `var(--one-fade-${name})`
  const stops = alphas.map((_, index) => {
    const visible = alphas[last - index] ?? 0
    return `rgba(0,0,0,${visible}) calc(${depth} * ${(index / last).toFixed(4)})`
  })
  return `linear-gradient(${DIRECTIONS[name]}, ${stops.join(', ')}, black ${depth})`
}

// strips never take touches.
function stripLayout(name: EdgeName, depth: number | string): CSSProperties {
  const base = { position: 'absolute' as const, pointerEvents: 'none' as const }
  switch (name) {
    case 'top':
      return { ...base, top: 0, left: 0, right: 0, height: depth }
    case 'bottom':
      return { ...base, bottom: 0, left: 0, right: 0, height: depth }
    case 'left':
      return { ...base, top: 0, bottom: 0, left: 0, width: depth }
    case 'right':
      return { ...base, top: 0, bottom: 0, right: 0, width: depth }
  }
}

// the color at the outer edge easing to transparent at the inner edge, with
// the color's own alpha as the ceiling. stops are percentages of the strip.
function stripGradient(name: EdgeName, edge: ResolvedEdge, color: ColorValue) {
  const alphas = sampleCurve(edge.curve)
  const last = alphas.length - 1
  const stops = alphas.map((_, index) => {
    const visible = alphas[last - index] ?? 0
    const paint = `color-mix(in srgb, ${String(color)} ${((1 - visible) * 100).toFixed(2)}%, transparent)`
    return `${paint} ${((index / last) * 100).toFixed(2)}%`
  })
  return `linear-gradient(${DIRECTIONS[name]}, ${stops.join(', ')})`
}

// over a scroll view each strip's depth follows its own scroll animation
function OverlayStrips({ fade, scroll }: { fade: ResolvedEdgeFade; scroll: boolean }) {
  return EDGES.map((name) => {
    const edge = fade[name]
    if (!edge) return null
    const depth = scroll ? `var(--one-fade-${name})` : Math.max(0, edge.size)
    return (
      <div
        key={name}
        data-one-edge-fade-strip={scroll ? name : undefined}
        style={{
          ...stripLayout(name, depth),
          backgroundImage: stripGradient(name, edge, edge.color ?? fade.color ?? 'black'),
        }}
      />
    )
  })
}

function scrolls(overflow: string) {
  return overflow === 'auto' || overflow === 'scroll'
}

// whether the child is a scroll view, and its direction, read once per render
// of the children rather than as it scrolls
function useScroller(children: ReactNode) {
  const ref = useRef<HTMLDivElement>(null)
  const [scroller, setScroller] = useState<'ltr' | 'rtl' | undefined>()
  useLayoutEffect(() => {
    const child = ref.current?.firstElementChild
    const style = child && getComputedStyle(child)
    setScroller(
      style && (scrolls(style.overflowX) || scrolls(style.overflowY))
        ? style.direction === 'rtl'
          ? 'rtl'
          : 'ltr'
        : undefined,
    )
  }, [children])
  return { ref, scroller }
}

// the page's direction decides start and end; server renders are ltr.
function documentIsRTL() {
  return typeof document !== 'undefined' && document.documentElement.dir === 'rtl'
}

// the scroller's timelines are scoped one level above the fade, since safari
// resolves a scoped timeline only for the scoping element's descendants. it
// draws no box, and stays mounted so the content never remounts
function TimelineScope({ children }: { children: ReactNode }) {
  return <div data-one-edge-fade-scope="">{children}</div>
}

export function EdgeFade(props: EdgeFadeProps) {
  const resolved = resolveEdges(props, documentIsRTL())
  const {
    top: _top,
    bottom: _bottom,
    left: _left,
    right: _right,
    start: _start,
    end: _end,
    size: _size,
    curve: _curve,
    mode: _mode,
    color: _color,
    radius,
    style,
    children,
    ...hostProps
  } = props
  const { borderRadius: styleRadius, ...cleanStyle } = domStyle(style)
  const resolvedRadius = resolveRadius(radius, styleRadius)
  const box: CSSProperties = {
    ...VIEW_BASE,
    ...cleanStyle,
    ...(resolvedRadius != null && { borderRadius: resolvedRadius, overflow: 'hidden' }),
  }
  const edges = EDGES.flatMap((name) => {
    const edge = resolved[name]
    return edge ? [{ name, edge }] : []
  })
  const { ref, scroller } = useScroller(children)
  // over a scroll view an edge starts at no depth and its scroll timeline deepens it
  const depths = Object.fromEntries(
    EDGES.flatMap((name) => {
      const size = `${resolved[name]?.size ?? 0}px`
      return scroller
        ? [[`--one-fade-${name}-size`, size]]
        : [[`--one-fade-${name}`, size]]
    }),
  )
  const scrollAttributes = scroller && {
    'data-one-edge-fade-scroll': resolved.mode,
    'data-rtl': scroller === 'rtl' ? '' : undefined,
  }

  if (resolved.mode === 'mask') {
    const maskImage = edges.map(({ name, edge }) => edgeMask(name, edge)).join(', ')
    const maskStyle: CSSProperties = edges.length
      ? { maskImage, maskComposite: 'intersect', maskRepeat: 'no-repeat' }
      : {}
    return (
      <TimelineScope>
        <div
          {...viewAttributes(hostProps)}
          {...scrollAttributes}
          ref={ref}
          style={{ ...box, ...depths, ...maskStyle }}
        >
          {children}
        </div>
      </TimelineScope>
    )
  }

  return (
    <TimelineScope>
      <div
        {...viewAttributes(hostProps)}
        {...scrollAttributes}
        ref={ref}
        style={{ ...box, ...depths }}
      >
        {children}
        <OverlayStrips fade={resolved} scroll={scroller != null} />
      </div>
    </TimelineScope>
  )
}
