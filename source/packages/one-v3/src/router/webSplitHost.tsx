import { useLayoutEffect, useRef, useState, type PointerEvent } from 'react'
import { HeaderToolbarRow, drawsToolbar } from './headerToolbarRow'
import { NavigatorScreens, WebStackScreens } from './Stack'
import type { CSSProperties } from '../jsx'
import type { SplitHostProps } from './Split'

// the sidebar slides by transform while the detail takes its final width in one layout
const SLIDE: KeyframeAnimationOptions = {
  duration: 240,
  easing: 'cubic-bezier(0.2, 0, 0, 1)',
}
// a sliding-out sidebar holds its last frame until react removes it
const slide = (el: HTMLElement, from: string, to: string) =>
  matchMedia('(prefers-reduced-motion: reduce)').matches
    ? null
    : el.animate([{ transform: from }, { transform: to }], { ...SLIDE, fill: 'forwards' })

const column: CSSProperties = {
  display: 'flex',
  flexDirection: 'column',
  minWidth: 0,
  minHeight: 0,
  overflow: 'auto',
}

export function WebSplitHost({
  sidebar,
  focusedSidebar,
  content,
  detail,
  collapsed,
  compactColumn,
  sidebarWidth,
  columnVisibility,
  screens,
  focused,
  dismissTo,
}: SplitHostProps) {
  const pane = useRef<HTMLElement>(null)
  const drag = useRef<{ id: number; x: number; width: number; rtl: boolean } | null>(null)
  const [measuredWidth, setMeasuredWidth] = useState<number>()
  const min = sidebarWidth?.min ?? 240
  const max = Math.max(min, sidebarWidth?.max ?? 480)
  const constrain = (width: number) => Math.max(min, Math.min(max, width))
  const width = constrain(measuredWidth ?? sidebarWidth?.ideal ?? 320)
  const showSidebar = collapsed
    ? compactColumn === 'sidebar'
    : columnVisibility !== 'detailOnly' &&
      (!content || columnVisibility !== 'doubleColumn')
  const showContent = collapsed
    ? compactColumn === 'content'
    : columnVisibility !== 'detailOnly'
  const showDetail = !collapsed || compactColumn === 'detail'
  // while the sidebar slides, a hidden one stays mounted above the widened detail, and the
  // detail's clip box reaches a sidebar width past each side so content gliding to its new
  // place is never cut at the detail's edge
  const [shown, setShown] = useState(showSidebar)
  const [moving, setMoving] = useState<'in' | 'out' | null>(null)
  if (shown !== showSidebar) {
    setShown(showSidebar)
    setMoving(collapsed ? null : showSidebar ? 'in' : 'out')
  }
  const leaving = moving === 'out'
  useLayoutEffect(() => {
    const el = pane.current
    if (!el || !moving || typeof getComputedStyle !== 'function') return
    const offscreen =
      getComputedStyle(el).direction === 'rtl' ? 'translateX(100%)' : 'translateX(-100%)'
    const animation =
      moving === 'in' ? slide(el, offscreen, 'none') : slide(el, 'none', offscreen)
    if (!animation) {
      setMoving(null)
      return
    }
    animation.onfinish = () => setMoving(null)
    return () => animation.cancel()
  }, [moving])

  useLayoutEffect(() => {
    if ((!collapsed && showSidebar) || !drag.current) return
    drag.current = null
    if (!collapsed && pane.current) pane.current.style.width = `${width}px`
  }, [collapsed, showSidebar, width])

  const cancelResize = (event: PointerEvent<HTMLDivElement>) => {
    if (drag.current?.id !== event.pointerId) return
    drag.current = null
    if (pane.current) pane.current.style.width = `${width}px`
  }

  const previous = screens[screens.findIndex((screen) => screen.key === focused.key) - 1]
  const back =
    collapsed &&
    previous &&
    focused.options.headerShown !== false &&
    focused.options.headerBackVisible !== false ? (
      <div style={{ padding: 8, flexShrink: 0 }}>
        <button type="button" onClick={() => dismissTo(previous.key)}>
          Back
        </button>
      </div>
    ) : null

  return (
    <div
      style={{
        display: 'flex',
        flex: 1,
        minHeight: 0,
        minWidth: 0,
        overflow: 'hidden',
        position: 'relative',
      }}
    >
      <aside
        ref={pane}
        style={{
          ...column,
          display: showSidebar || leaving ? 'flex' : 'none',
          flex: collapsed ? 1 : '0 0 auto',
          width: collapsed ? undefined : width,
          position: leaving ? 'absolute' : 'relative',
          ...(moving ? { zIndex: 2 } : null),
          ...(leaving
            ? { insetBlock: 0, insetInlineStart: 0, pointerEvents: 'none' }
            : null),
          overflow: 'visible',
        }}
      >
        <div style={{ ...column, flex: 1 }}>
          {drawsToolbar && focusedSidebar && <HeaderToolbarRow screen={focusedSidebar} />}
          {focusedSidebar && (
            <NavigatorScreens
              screens={sidebar}
              focused={focusedSidebar}
              inactive="pause"
            />
          )}
        </div>
        {showSidebar && !collapsed && (
          <div
            role="separator"
            tabIndex={0}
            aria-label="Sidebar width"
            aria-orientation="vertical"
            aria-valuemin={min}
            aria-valuemax={max}
            aria-valuenow={width}
            style={{
              position: 'absolute',
              insetBlock: 0,
              insetInlineEnd: -3,
              width: 6,
              cursor: 'col-resize',
              touchAction: 'none',
              zIndex: 1,
            }}
            onKeyDown={(event) => {
              if (event.metaKey || event.ctrlKey || event.altKey) return
              const step =
                getComputedStyle(event.currentTarget).direction === 'rtl' ? -16 : 16
              const sizes: Record<string, number | undefined> = {
                ArrowLeft: width - step,
                ArrowRight: width + step,
                Home: min,
                End: max,
              }
              const next = sizes[event.key]
              if (next === undefined) return
              event.preventDefault()
              setMeasuredWidth(constrain(next))
            }}
            onPointerDown={(event) => {
              if (event.button !== 0 || drag.current) return
              event.preventDefault()
              event.currentTarget.setPointerCapture(event.pointerId)
              drag.current = {
                id: event.pointerId,
                x: event.clientX,
                width,
                rtl: getComputedStyle(event.currentTarget).direction === 'rtl',
              }
            }}
            onPointerMove={(event) => {
              const start = drag.current
              if (!start || start.id !== event.pointerId || !pane.current) return
              const delta = start.rtl ? start.x - event.clientX : event.clientX - start.x
              pane.current.style.width = `${constrain(start.width + delta)}px`
            }}
            onPointerUp={(event) => {
              const start = drag.current
              if (!start || start.id !== event.pointerId) return
              drag.current = null
              const delta = start.rtl ? start.x - event.clientX : event.clientX - start.x
              const next = constrain(start.width + delta)
              if (pane.current) pane.current.style.width = `${next}px`
              setMeasuredWidth(next)
            }}
            onPointerCancel={cancelResize}
            onLostPointerCapture={cancelResize}
          />
        )}
      </aside>
      {content && (
        <section
          style={{
            ...column,
            display: showContent ? 'flex' : 'none',
            flex: collapsed ? 1 : '0 1 320px',
          }}
        >
          {compactColumn === 'content' && back}
          {content.element}
        </section>
      )}
      <section
        style={{
          ...column,
          display: showDetail ? 'flex' : 'none',
          flex: 1,
          ...(moving ? { marginInline: -width, paddingInline: width } : null),
        }}
      >
        {compactColumn === 'detail' && back}
        <WebStackScreens screens={detail} dismissTo={dismissTo} />
      </section>
    </div>
  )
}
