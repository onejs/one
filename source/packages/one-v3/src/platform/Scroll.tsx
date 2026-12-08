import {
  useCallback,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  type CSSProperties,
  type PointerEvent,
  type Ref,
  type UIEvent,
} from 'react'
import { useGesture } from './gestures'
import { seekScrollEnd, stopScrollEndSeek } from './scrollEndSeek'
import { mountScrollOffset, resolveScrollOffset } from './scrollOffset'
import type { ScrollEvent, ScrollProps } from './scrollTypes'

export type { ScrollEvent, ScrollHandle, ScrollProps } from './scrollTypes'

const vertical: CSSProperties = { overflowX: 'hidden', overflowY: 'auto' }
const horizontal: CSSProperties = { overflowX: 'auto', overflowY: 'hidden' }
const contentBox: CSSProperties = { display: 'flex', flexShrink: 0 }

function stopSeekingOnPointerDown({ currentTarget }: PointerEvent<HTMLDivElement>) {
  stopScrollEndSeek(currentTarget)
}

export function Scroll({
  axis = 'y',
  children,
  contentInset,
  contentStyle,
  enabled = true,
  gesture,
  onContentLayout,
  onScroll,
  onViewportLayout,
  paging,
  ref,
  scrollOffset,
  showsHorizontalScrollIndicator = true,
  showsVerticalScrollIndicator = true,
  startsAtEnd,
  style,
  'data-testid': testID,
  'data-one-id': interactionId,
  'data-one-ignore': interactionIgnore,
  viewportRef,
}: ScrollProps & { viewportRef?: Ref<HTMLDivElement> }) {
  const view = useRef<HTMLDivElement>(null)
  const attachGesture = useGesture(gesture)
  const attach = useCallback(
    (node: HTMLDivElement | null) => {
      view.current = node
      const detach = attachGesture(node)
      return () => {
        if (node) stopScrollEndSeek(node)
        detach?.()
        view.current = null
      }
    },
    [attachGesture],
  )
  const content = useRef<HTMLDivElement>(null)
  const touching = useRef(false)
  const dragging = useRef(false)
  // the compositor applies a passive wheel before its listener runs, so the edge
  // test and the drag origin use the offset the last scroll event reported.
  const reported = useRef<{ x: number; y: number }>(undefined)
  const xAxis = axis === 'x'
  const top = contentInset?.top ?? 0
  const left = contentInset?.left ?? 0
  const offsetOutputs = resolveScrollOffset(scrollOffset, axis)
  const scrollOffsetX = offsetOutputs?.x
  const scrollOffsetY = offsetOutputs?.y

  useLayoutEffect(() => {
    const node = view.current
    if (!node || (!scrollOffsetX && !scrollOffsetY)) return
    return mountScrollOffset(
      node,
      { x: scrollOffsetX, y: scrollOffsetY },
      { x: left, y: top },
    )
  }, [left, scrollOffsetX, scrollOffsetY, top])

  useImperativeHandle(viewportRef, () => view.current!, [attach])
  useImperativeHandle(
    ref,
    () => ({
      scrollTo({ x, y, animated = true }) {
        const node = view.current
        if (!node) return
        stopScrollEndSeek(node)
        node.scrollTo({
          left: x + left,
          top: y + top,
          behavior: animated ? 'smooth' : 'instant',
        })
      },
      scrollToEnd({ animated = true } = {}) {
        const node = view.current
        if (node) seekScrollEnd(node, xAxis, animated)
      },
    }),
    [left, top, xAxis],
  )

  useLayoutEffect(() => {
    const node = view.current
    if (!node || !startsAtEnd) return
    // the browser clamps the offset to the scroll range.
    if (xAxis) node.scrollLeft = Number.MAX_SAFE_INTEGER
    else node.scrollTop = Number.MAX_SAFE_INTEGER
  }, [startsAtEnd, xAxis])

  const onScrollRef = useRef(onScroll)
  const onViewportLayoutRef = useRef(onViewportLayout)
  const onContentLayoutRef = useRef(onContentLayout)
  useLayoutEffect(() => {
    onScrollRef.current = onScroll
    onViewportLayoutRef.current = onViewportLayout
    onContentLayoutRef.current = onContentLayout
  })
  const hasOnScroll = Boolean(onScroll)
  const hasViewportLayout = Boolean(onViewportLayout)
  const hasContentLayout = Boolean(onContentLayout)

  useLayoutEffect(() => {
    const node = view.current
    const inner = content.current
    if (!node || !inner || (!hasViewportLayout && !hasContentLayout)) return
    const observer = new ResizeObserver((entries) => {
      for (const { target, contentRect } of entries) {
        const { width, height } = contentRect
        if (target === node) onViewportLayoutRef.current?.({ width, height })
        else
          onContentLayoutRef.current?.({
            width: inner.offsetWidth,
            height: inner.offsetHeight,
          })
      }
    })
    if (hasViewportLayout) observer.observe(node)
    if (hasContentLayout) observer.observe(inner)
    return () => observer.disconnect()
  }, [hasContentLayout, hasViewportLayout])

  const report = useCallback(
    (
      node: HTMLDivElement,
      phase: ScrollEvent['phase'],
      userInitiated?: boolean,
      from?: { x: number; y: number },
    ) => {
      const inner = content.current
      if (!inner) return
      const offset = from ?? { x: node.scrollLeft, y: node.scrollTop }
      if (!from) reported.current = offset
      onScrollRef.current?.({
        phase,
        userInitiated: userInitiated ?? dragging.current,
        offset: { x: offset.x - left, y: offset.y - top },
        viewport: { width: node.clientWidth, height: node.clientHeight },
        content: { width: inner.offsetWidth, height: inner.offsetHeight },
        velocity: { x: 0, y: 0 },
      })
    },
    [left, top],
  )
  const begin = useCallback(
    (node: HTMLDivElement, from?: { x: number; y: number }) => {
      if (dragging.current) return
      dragging.current = true
      report(node, 'drag-start', undefined, from)
    },
    [report],
  )
  const startTouch = useCallback(() => {
    touching.current = true
  }, [])
  const endTouch = useCallback(() => {
    touching.current = false
  }, [])
  useLayoutEffect(() => {
    const node = view.current
    if (!node) return
    const handleWheel = ({ deltaX, deltaY }: WheelEvent) => {
      stopScrollEndSeek(node)
      if (!onScrollRef.current) return
      const delta = xAxis ? deltaX : deltaY
      const from = reported.current ?? { x: node.scrollLeft, y: node.scrollTop }
      const offset = xAxis ? from.x : from.y
      const max = xAxis
        ? node.scrollWidth - node.clientWidth
        : node.scrollHeight - node.clientHeight
      if ((delta < 0 && offset > 0) || (delta > 0 && offset < max)) begin(node, from)
    }
    // drag bookkeeping does not cancel scrolling, so the compositor can start it immediately.
    node.addEventListener('wheel', handleWheel, { passive: true })
    return () => node.removeEventListener('wheel', handleWheel)
  }, [begin, xAxis])
  const handleScroll = useCallback(
    ({ currentTarget }: UIEvent<HTMLDivElement>) => {
      if (touching.current) begin(currentTarget)
      report(currentTarget, 'scroll')
    },
    [begin, report],
  )
  const handleScrollEnd = useCallback(
    ({ currentTarget }: UIEvent<HTMLDivElement>) => {
      if (dragging.current) {
        dragging.current = false
        report(currentTarget, 'drag-end', true)
      }
      if (paging) report(currentTarget, 'momentum-end')
    },
    [paging, report],
  )

  const showsIndicator = xAxis
    ? showsHorizontalScrollIndicator
    : showsVerticalScrollIndicator
  return (
    <div
      data-testid={testID}
      data-one-id={interactionId}
      data-one-ignore={interactionIgnore}
      ref={attach}
      style={{
        display: 'flex',
        flexDirection: xAxis ? 'row' : 'column',
        flexGrow: 1,
        flexShrink: 1,
        minWidth: 0,
        minHeight: 0,
        ...(enabled ? (xAxis ? horizontal : vertical) : { overflow: 'hidden' }),
        scrollSnapType: paging ? `${axis} mandatory` : undefined,
        scrollbarWidth: showsIndicator ? 'auto' : 'none',
        ...style,
      }}
      onPointerDown={stopSeekingOnPointerDown}
      onTouchStart={hasOnScroll ? startTouch : undefined}
      onTouchEnd={hasOnScroll ? endTouch : undefined}
      onTouchCancel={hasOnScroll ? endTouch : undefined}
      onScroll={hasOnScroll ? handleScroll : undefined}
      onScrollEnd={hasOnScroll ? handleScrollEnd : undefined}
    >
      <div
        style={{
          ...contentBox,
          flexDirection: xAxis ? 'row' : 'column',
          paddingTop: top,
          paddingRight: contentInset?.right,
          paddingBottom: contentInset?.bottom,
          paddingLeft: left,
          flexGrow: contentStyle?.flexGrow,
        }}
      >
        <div
          ref={content}
          style={{
            ...contentBox,
            flexDirection: xAxis ? 'row' : 'column',
            ...contentStyle,
          }}
        >
          {children}
        </div>
      </div>
    </div>
  )
}
