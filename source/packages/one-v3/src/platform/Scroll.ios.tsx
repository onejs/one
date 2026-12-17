import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { useScrollInsets } from '@one/runtime/ios/scroll-insets'
import {
  ScrollFlag,
  ScrollOrigin,
  ScrollPhase,
  Toggle,
  type ScrollProps as CoreScrollProps,
} from '@one/runtime/web/coreContract'
import { Box, ScrollView, type PeachInstance } from '@one/runtime/web/react-client'
import {
  useCallback,
  useEffect,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type CSSProperties,
} from 'react'
import { Gestures, useGesture } from './gestures.native'
import { useNativeHandle } from './nativeHandle.ios'
import { mountScrollOffset, resolveScrollOffset } from './scrollOffset.native'
import type { ScrollEvent, ScrollProps } from './scrollTypes'
import type {} from '@one/runtime/native/hostCallContract'

export type { ScrollEvent, ScrollHandle, ScrollProps } from './scrollTypes'

const phases = {
  [ScrollPhase.moved]: 'scroll',
  [ScrollPhase.dragBegan]: 'drag-start',
  [ScrollPhase.dragEnded]: 'drag-end',
  [ScrollPhase.momentumBegan]: 'momentum-start',
  [ScrollPhase.momentumEnded]: 'momentum-end',
  [ScrollPhase.toTop]: 'scroll-to-top',
} as const satisfies Record<number, ScrollEvent['phase']>

const refreshStyle = { position: 'absolute', width: 0, height: 0 } as const

type Size = { width: number; height: number }
export function Scroll({
  axis = 'y',
  bounces,
  children,
  contentStyle,
  contentInset,
  directionalLockEnabled,
  enabled = true,
  onNativeHandle,
  gesture,
  paging,
  snapOffsets,
  deceleration,
  refresh,
  onContentLayout,
  onScroll,
  onViewportLayout,
  ref,
  scrollEventThrottle = 0,
  scrollOffset,
  style,
  'data-testid': testID,
  'data-one-id': interactionId,
  'data-one-ignore': interactionIgnore,
  ...options
}: ScrollProps) {
  const scroll = useRef<PeachInstance>(null)
  const attachGesture = useGesture(gesture)
  const attach = useCallback(
    (node: PeachInstance | null) => {
      scroll.current = node
      if (!node) return
      const detach = attachGesture(node)
      return () => {
        detach?.()
        scroll.current = null
      }
    },
    [attachGesture],
  )
  const content = useRef<PeachInstance>(null)
  const viewport = useRef<Size>({ width: 0, height: 0 })
  const contentSize = useRef<Size>({ width: 0, height: 0 })
  const lastScroll = useRef(0)
  const pendingScroll = useRef<{ event: ScrollEvent; timeMs: number } | null>(null)
  const scrollTimer = useRef<ReturnType<typeof setTimeout> | null>(null)
  const onScrollRef = useRef(onScroll)
  useEffect(
    () => () => {
      if (scrollTimer.current) clearTimeout(scrollTimer.current)
    },
    [],
  )
  const [startsAtEnd] = useState(options.startsAtEnd)
  const startedAtEnd = useRef(false)
  const horizontal = axis === 'x'
  const ios = process.env.VXRN_PLATFORM === 'ios'
  const layoutInset = ios ? undefined : contentInset
  useNativeHandle(scroll, ios ? onNativeHandle : undefined)
  const insetX = layoutInset?.left ?? 0
  const insetY = layoutInset?.top ?? 0
  const offsetOutputs = resolveScrollOffset(scrollOffset, axis)
  const scrollOffsetX = offsetOutputs?.x
  const scrollOffsetY = offsetOutputs?.y

  useLayoutEffect(() => {
    const node = scroll.current
    if (!node || (!scrollOffsetX && !scrollOffsetY)) return
    return mountScrollOffset(node, { x: scrollOffsetX, y: scrollOffsetY })
  }, [scrollOffsetX, scrollOffsetY])
  // the cross axis never scrolls, so as on the web it has no scroll bar
  const indicators = horizontal
    ? { showsVerticalScrollIndicator: false }
    : { showsHorizontalScrollIndicator: false }
  const { automaticInsets } = useScrollInsets(
    ios,
    { ...options, ...indicators, startsAtEnd, scrollEventThrottle },
    horizontal,
    scroll,
    content,
    { usesNativeTouchCancellation: true, reportsOneScroll: true },
  )
  const hasOnScroll = Boolean(onScroll)
  const forwardScrollReport = useCallback(
    (event: ScrollEvent) => onScrollRef.current?.(event),
    [],
  )
  useLayoutEffect(() => {
    onScrollRef.current = onScroll
  })
  useLayoutEffect(() => {
    const node = scroll.current
    if (node)
      node.container.core.observeScrollReport?.(
        node.node,
        hasOnScroll ? forwardScrollReport : null,
      )
  }, [hasOnScroll, forwardScrollReport])
  const startAtEndIfReady = useCallback(() => {
    if (ios || !startsAtEnd || startedAtEnd.current || !scroll.current) return
    const view = horizontal ? viewport.current.width : viewport.current.height
    const inner = horizontal ? contentSize.current.width : contentSize.current.height
    if (view <= 0 || inner <= 0) return
    startedAtEnd.current = true
    __peachCall('scrollToEnd', scroll.current.node, 0, Number(horizontal))
  }, [horizontal, ios, startsAtEnd])
  const bounce = options.alwaysBounceVertical
  const record: CoreScrollProps = {
    flags:
      (horizontal ? ScrollFlag.horizontal : 0) |
      (paging ? ScrollFlag.paging : 0) |
      (bounces === false ? ScrollFlag.noBounce : 0) |
      (directionalLockEnabled ? ScrollFlag.directionalLock : 0) |
      (enabled ? 0 : ScrollFlag.disabled),
    alwaysBounce:
      horizontal || bounce === undefined
        ? Toggle.default
        : bounce
          ? Toggle.on
          : Toggle.off,
    deceleration: deceleration === 'fast' ? 2 : deceleration === 'normal' ? 1 : 0,
    decelerationRate: 0,
    snapInterval: 0,
    snapAlignment: 0,
    snapOffsets: snapOffsets ?? [],
    refreshBaseTopInset:
      ios && !horizontal && refresh ? automaticInsets.top + (contentInset?.top ?? 0) : 0,
    refreshProgressViewOffset: ios && !horizontal ? (refresh?.offset ?? 0) : 0,
    adjustedInset: ios
      ? {
          top: automaticInsets.top + (contentInset?.top ?? 0),
          right: automaticInsets.right + (contentInset?.right ?? 0),
          bottom: automaticInsets.bottom + (contentInset?.bottom ?? 0),
          left: automaticInsets.left + (contentInset?.left ?? 0),
        }
      : undefined,
  }

  useImperativeHandle(
    ref,
    () => ({
      scrollTo({ x, y, animated = true }) {
        if (scroll.current)
          __peachCall(
            'scrollTo',
            scroll.current.node,
            x + insetX,
            y + insetY,
            Number(animated),
          )
      },
      scrollToEnd({ animated = true } = {}) {
        if (scroll.current)
          __peachCall(
            'scrollToEnd',
            scroll.current.node,
            animated ? 2 : 0,
            Number(horizontal),
          )
      },
    }),
    [horizontal, insetX, insetY],
  )

  const insetStyle: CSSProperties = {
    display: 'flex',
    flexDirection: horizontal ? 'row' : 'column',
    flexGrow: contentStyle?.flexGrow,
    flexShrink: 0,
    paddingTop: layoutInset?.top,
    paddingRight: layoutInset?.right,
    paddingBottom: layoutInset?.bottom,
    paddingLeft: layoutInset?.left,
  }
  const scrollContent = (
    <Box
      ref={content}
      cssStyle={{
        display: 'flex',
        flexDirection: horizontal ? 'row' : 'column',
        flexShrink: 0,
        ...contentStyle,
      }}
      onFrame={({ frame: { width, height }, size }) => {
        if (contentSize.current.width === width && contentSize.current.height === height)
          return
        contentSize.current = size ?? { width, height }
        startAtEndIfReady()
        onContentLayout?.(contentSize.current)
      }}
    >
      {children}
    </Box>
  )

  return (
    <ScrollView
      ref={attach}
      scroll={record}
      cssStyle={{
        display: 'flex',
        flexGrow: 1,
        flexShrink: 1,
        flexDirection: horizontal ? 'row' : 'column',
        overflow: 'scroll',
        ...style,
      }}
      accessibility={{ identifier: testID }}
      interactionId={interactionId}
      interactionIgnore={interactionIgnore === true || interactionIgnore === 'true'}
      onFrame={({ frame: { width, height }, size }) => {
        viewport.current = size ?? { width, height }
        startAtEndIfReady()
        onViewportLayout?.(viewport.current)
      }}
      onScroll={
        onScroll &&
        ((event) => {
          const payload = {
            phase: phases[event.phase],
            userInitiated: event.origin === ScrollOrigin.user,
            followingEnd: event.followingEnd,
            offset: ios
              ? event.offset
              : { x: event.offset.x - insetX, y: event.offset.y - insetY },
            velocity: event.velocity,
            viewport: viewport.current,
            content: contentSize.current,
          }
          if (ios) {
            onScroll(payload)
            return
          }
          if (
            event.phase === ScrollPhase.moved &&
            event.origin !== ScrollOrigin.layoutCorrection &&
            scrollEventThrottle > 0
          ) {
            const elapsed = lastScroll.current
              ? event.timeMs - lastScroll.current
              : Infinity
            if (elapsed < scrollEventThrottle) {
              pendingScroll.current = { event: payload, timeMs: event.timeMs }
              if (!scrollTimer.current) {
                scrollTimer.current = setTimeout(
                  () => {
                    scrollTimer.current = null
                    const next = pendingScroll.current
                    pendingScroll.current = null
                    if (next) {
                      lastScroll.current = next.timeMs
                      onScrollRef.current?.(next.event)
                    }
                  },
                  Math.max(1, Math.ceil(scrollEventThrottle - elapsed)),
                )
              }
              return
            }
          }
          if (scrollTimer.current) {
            clearTimeout(scrollTimer.current)
            scrollTimer.current = null
          }
          pendingScroll.current = null
          lastScroll.current = event.phase === ScrollPhase.moved ? event.timeMs : 0
          onScroll(payload)
        })
      }
    >
      {refresh && ios ? (
        <Box
          rnStyle={refreshStyle}
          nativeContainer={{
            kind: 'refreshControl',
            // scroll_record.h RefreshControl
            payload: new ContainerRecord(ContainerKind.refreshControl)
              .flag(refresh.refreshing)
              .number(0)
              .color(undefined)
              .color(undefined)
              .string('')
              .number(refresh.offset ?? 0)
              .bytes(),
            onEvent: refresh.onRefresh,
          }}
        />
      ) : null}
      {ios ? scrollContent : <Box cssStyle={insetStyle}>{scrollContent}</Box>}
    </ScrollView>
  )
}
