import { useScrollInsets } from '@one/runtime/ios/scroll-insets'
import {
  nativeAccessibility,
  type NativeAccessibilityProps,
} from '@one/runtime/native/accessibility'
import { nativeLayoutEvent } from '@one/runtime/native/view-host'
import { useNativeResponder } from '@one/runtime/react-native/gesture-responder'
import { PlatformValue, platformValue } from '@one/runtime/value/client'
import { KERNEL_OP, KernelBuilder } from '@one/runtime/value/kernel-client'
import {
  ScrollFlag,
  ScrollPhase,
  Toggle,
  type PeachRect,
  type PeachScrollEvent,
  type ScrollProps,
} from '@one/runtime/web/coreContract'
import {
  Box,
  CoreContext,
  ScrollView as CoreScroll,
  type PeachInstance,
} from '@one/runtime/web/react-client'
import {
  Children,
  cloneElement,
  forwardRef,
  isValidElement,
  useCallback,
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type Key,
  type ReactElement,
  type ReactNode,
  type RefObject,
} from 'react'
import ScrollViewContext, {
  HORIZONTAL,
  VERTICAL,
} from 'react-native/Libraries/Components/ScrollView/ScrollViewContext'
import TextInputState from 'react-native/Libraries/Components/TextInput/TextInputState'
import { androidScrollRefresh } from '../android/scroll-refresh'
import { findNodeHandle, instanceForTag } from './native-renderer'
import { dispatchAnimatedEvent, observeAnimatedEvents } from './reanimated-events'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { NativeStyle } from '@one/runtime/core/style/schema-source'
import type { ViewProps } from '@one/runtime/react-native/View'

type Point = { x: number; y: number }
type Size = { width: number; height: number }
// the payload every scroll callback receives. iOS sends contentInset
// alongside the offset and the sizes on every scroll event, and tail-anchored
// feeds read its bottom edge to work out how far the reader is from the end,
// so every synthetic event has to carry the same shape.
export type ScrollNativeEvent = {
  contentInset: ScrollContentInset
  contentOffset: { x: number; y: number }
  contentSize: { width: number; height: number }
  layoutMeasurement: { width: number; height: number }
  zoomScale: number
  uikitVerticalVelocity?: number
  // an end of drag's lift, in points per millisecond, and where it rests
  velocity?: { x: number; y: number }
  targetContentOffset?: { x: number; y: number }
}

export interface ScrollContentInset {
  top: number
  bottom: number
  left: number
  right: number
}
export type NativeScrollEvent = ScrollNativeEvent
type ScrollHandler = (event: { nativeEvent: NativeScrollEvent; target: unknown }) => void

export type ScrollViewProps = NativeAccessibilityProps & {
  children?: ReactNode
  style?: StyleProp<NativeStyle>
  pointerEvents?: ViewProps['pointerEvents']
  contentContainerStyle?: StyleProp<NativeStyle>
  refreshControl?: ReactNode
  contentInset?: Partial<NativeScrollEvent['contentInset']>
  contentOffset?: Point
  contentInsetAdjustmentBehavior?: 'automatic' | 'scrollableAxes' | 'never' | 'always'
  automaticallyAdjustKeyboardInsets?: boolean
  horizontal?: boolean | null
  scrollEnabled?: boolean
  nestedScrollEnabled?: boolean
  bounces?: boolean
  alwaysBounceVertical?: boolean
  alwaysBounceHorizontal?: boolean
  pagingEnabled?: boolean
  directionalLockEnabled?: boolean
  decelerationRate?: 'normal' | 'fast' | number
  snapToInterval?: number
  snapToAlignment?: 'start' | 'center' | 'end'
  snapToOffsets?: readonly number[]
  snapToStart?: boolean
  snapToEnd?: boolean
  disableIntervalMomentum?: boolean
  keyboardShouldPersistTaps?: 'never' | 'handled' | 'always' | boolean
  disableScrollViewPanResponder?: boolean
  keyboardDismissMode?: 'none' | 'on-drag' | 'interactive'
  scrollsToTop?: boolean
  showsHorizontalScrollIndicator?: boolean
  showsVerticalScrollIndicator?: boolean
  automaticallyAdjustsScrollIndicatorInsets?: boolean
  indicatorStyle?: 'default' | 'black' | 'white'
  scrollIndicatorInsets?: Partial<NativeScrollEvent['contentInset']>
  scrollEventThrottle?: number
  maintainVisibleContentPosition?: {
    minIndexForVisible: number
    autoscrollToTopThreshold?: number | null
  } | null
  onScroll?: ScrollHandler
  onScrollBeginDrag?: ScrollHandler
  onScrollEndDrag?: ScrollHandler
  onMomentumScrollBegin?: ScrollHandler
  onMomentumScrollEnd?: ScrollHandler
  onScrollToTop?: ScrollHandler
  stickyHeaderIndices?: readonly number[]
  onContentSizeChange?: (width: number, height: number) => void
  onLayout?: (event: { nativeEvent: { layout: PeachRect }; target: unknown }) => void
}

export type ScrollViewHandle = {
  scrollTo(
    options?: { x?: number; y?: number; animated?: boolean } | number,
    deprecatedX?: number,
    deprecatedAnimated?: boolean,
  ): void
  scrollToEnd(options?: { animated?: boolean }): void
  flashScrollIndicators(): void
  getScrollableNode(): number | null
  getInnerViewNode(): number | null
  getNativeScrollRef(): PeachInstance | null
}

// react native's ScrollView.js styles
const BASE_VERTICAL = {
  flexGrow: 1,
  flexShrink: 1,
  flexDirection: 'column',
  overflow: 'scroll',
} as const
const BASE_HORIZONTAL = {
  flexGrow: 1,
  flexShrink: 1,
  flexDirection: 'row',
  overflow: 'scroll',
} as const
const CONTENT_HORIZONTAL = { flexDirection: 'row' } as const
const SCROLL_EVENTS = {
  [ScrollPhase.moved]: 'onScroll',
  [ScrollPhase.dragBegan]: 'onScrollBeginDrag',
  [ScrollPhase.dragEnded]: 'onScrollEndDrag',
  [ScrollPhase.momentumBegan]: 'onMomentumScrollBegin',
  [ScrollPhase.momentumEnded]: 'onMomentumScrollEnd',
  [ScrollPhase.toTop]: 'onScrollToTop',
} as const

const STICKY_HEADER = { zIndex: 10 } as const
const STICKY_CHILD = { flex: 1 } as const
type StickyChild = Pick<ScrollViewProps, 'style' | 'onLayout'>
type ReportHeader = (key: Key, y?: number) => void

function StickyHeader({
  child,
  headerKey,
  nextY,
  inset,
  scroll,
  report,
}: {
  child: ReactElement<StickyChild>
  headerKey: Key
  nextY: number | undefined
  inset: number
  scroll: RefObject<PeachInstance | null>
  report: ReportHeader
}) {
  const header = useRef<PeachInstance>(null)
  const [geometry, setGeometry] = useState<{ y: number; height: number }>()
  useLayoutEffect(() => () => report(headerKey), [headerKey, report])
  useLayoutEffect(() => {
    const host = scroll.current
    const target = header.current
    if (!geometry || !host || !target) return
    const { y, height } = geometry
    const kernel = new KernelBuilder()
    const offset = kernel.instruction(KERNEL_OP.input)
    const threshold = kernel.instruction(KERNEL_OP.constant, 0, 0, 0, y - inset)
    const delta = kernel.instruction(KERNEL_OP.sub, offset, threshold)
    const zero = kernel.instruction(KERNEL_OP.constant)
    let translation = kernel.instruction(KERNEL_OP.max, delta, zero)
    if (nextY !== undefined && nextY - height >= y) {
      const limit = kernel.instruction(KERNEL_OP.constant, 0, 0, 0, nextY - height - y)
      translation = kernel.instruction(KERNEL_OP.min, translation, limit)
    }
    target.container.core.motion(target.node, kernel, translation, {
      node: host.node,
      axis: 'y',
    })
  }, [geometry, inset, nextY, scroll])
  return (
    <Box
      ref={header}
      rnStyle={[child.props.style, STICKY_HEADER]}
      onFrame={({ frame }) => {
        setGeometry((previous) =>
          previous?.y === frame.y && previous.height === frame.height
            ? previous
            : { y: frame.y, height: frame.height },
        )
        report(headerKey, frame.y)
        child.props.onLayout?.(nativeLayoutEvent(header.current, frame))
      }}
    >
      {cloneElement(child, { style: STICKY_CHILD, onLayout: undefined })}
    </Box>
  )
}

function StickyHeaders({
  children,
  indices,
  inset,
  scroll,
}: {
  children: ReactNode
  indices: readonly number[]
  inset: number
  scroll: RefObject<PeachInstance | null>
}) {
  const [positions, setPositions] = useState(() => new Map<Key, number>())
  const report = useCallback<ReportHeader>((key, y) => {
    setPositions((before) => {
      if (before.get(key) === y) return before
      const after = new Map(before)
      if (y === undefined) after.delete(key)
      else after.set(key, y)
      return after
    })
  }, [])
  const items = Children.toArray(children)
  return items.map((child, index) => {
    const sticky = indices.indexOf(index)
    if (sticky < 0 || !isValidElement<StickyChild>(child)) return child
    const nextIndex = indices[sticky + 1]
    const next = nextIndex === undefined ? undefined : items[nextIndex]
    const nextKey =
      nextIndex === undefined || !isValidElement(next)
        ? undefined
        : (next.key ?? nextIndex)
    return (
      <StickyHeader
        key={child.key ?? index}
        headerKey={child.key ?? index}
        child={child}
        nextY={nextKey === undefined ? undefined : positions.get(nextKey)}
        inset={inset}
        scroll={scroll}
        report={report}
      />
    )
  })
}
function scrollProps(
  props: ScrollViewProps,
): ScrollProps & { adjustedInset: NativeScrollEvent['contentInset'] } {
  const horizontal = props.horizontal === true
  const always = horizontal ? props.alwaysBounceHorizontal : props.alwaysBounceVertical
  const rate = props.decelerationRate
  const refresh =
    !horizontal && isValidElement<{ progressViewOffset?: number }>(props.refreshControl)
      ? props.refreshControl
      : null
  return {
    flags:
      (horizontal ? ScrollFlag.horizontal : 0) |
      (props.bounces === false ? ScrollFlag.noBounce : 0) |
      (props.pagingEnabled ? ScrollFlag.paging : 0) |
      (props.directionalLockEnabled ? ScrollFlag.directionalLock : 0) |
      (props.snapToStart === false ? ScrollFlag.noSnapToStart : 0) |
      (props.snapToEnd === false ? ScrollFlag.noSnapToEnd : 0) |
      (props.disableIntervalMomentum ? ScrollFlag.disableIntervalMomentum : 0) |
      (props.nestedScrollEnabled ? ScrollFlag.nested : 0) |
      (props.scrollEnabled === false ? ScrollFlag.disabled : 0),
    alwaysBounce: always === undefined ? Toggle.default : always ? Toggle.on : Toggle.off,
    deceleration:
      rate === undefined ? 0 : rate === 'normal' ? 1 : rate === 'fast' ? 2 : 3,
    decelerationRate: typeof rate === 'number' ? rate : 0,
    snapInterval: props.snapToInterval ?? 0,
    snapAlignment:
      props.snapToAlignment === 'center' ? 1 : props.snapToAlignment === 'end' ? 2 : 0,
    snapOffsets: props.snapToOffsets ?? [],
    contentOffset: props.contentOffset,
    refreshBaseTopInset: refresh ? (props.contentInset?.top ?? 0) : 0,
    refreshProgressViewOffset: refresh?.props.progressViewOffset ?? 0,
    adjustedInset: {
      top: props.contentInset?.top ?? 0,
      left: props.contentInset?.left ?? 0,
      bottom: props.contentInset?.bottom ?? 0,
      right: props.contentInset?.right ?? 0,
    },
  }
}

export const ScrollView = Object.assign(
  forwardRef<ScrollViewHandle, ScrollViewProps>(function ScrollView(props, ref) {
    const scroll = useRef<PeachInstance>(null)
    const content = useRef<PeachInstance>(null)
    const viewport = useRef<Size>({ width: 0, height: 0 })
    const contentSize = useRef<Size>({ width: 0, height: 0 })
    const lastScroll = useRef<number | null>(null)
    const [animatedEvents, setAnimatedEvents] = useState(false)
    const frameHandlers = useRef<{
      viewport(frame: PeachRect): void
      content(frame: PeachRect): void
    }>(null)
    useLayoutEffect(() => observeAnimatedEvents(scroll.current!, setAnimatedEvents), [])
    const horizontal = props.horizontal === true
    const android = process.env.VXRN_PLATFORM === 'android'
    const core = useContext(CoreContext)
    const keyboardVisible = useMemo(
      () =>
        android && core ? platformValue(core, PlatformValue.keyboardVisible) : undefined,
      [android, core],
    )
    const tapMode = props.keyboardShouldPersistTaps
    const dismissibleInput = () => {
      const input = TextInputState.currentlyFocusedInput()
      return input && TextInputState.isTextInput(input) && keyboardVisible?.get()
        ? input
        : null
    }
    const dismissibleTarget = (target: number) => {
      const instance = instanceForTag(target)
      return instance && !TextInputState.isTextInput(instance)
    }
    const responder = useNativeResponder(
      android &&
        tapMode !== 'always' &&
        tapMode !== true &&
        !props.disableScrollViewPanResponder
        ? {
            onStartShouldSetResponderCapture: ({ target }: { target: number }) =>
              tapMode !== 'handled' &&
              !!dismissibleInput() &&
              !!dismissibleTarget(target),
            onStartShouldSetResponder: ({ target }: { target: number }) =>
              tapMode === 'handled' &&
              !!dismissibleInput() &&
              !!dismissibleTarget(target),
            onResponderRelease: ({ target }: { target: number }) => {
              const input = dismissibleInput()
              if (input && dismissibleTarget(target)) TextInputState.blurTextInput(input)
            },
          }
        : {},
      scroll,
    )
    const anchorIndex = props.maintainVisibleContentPosition?.minIndexForVisible
    const anchorThreshold = props.maintainVisibleContentPosition?.autoscrollToTopThreshold
    const hasAndroidAnchor = useRef(false)
    useLayoutEffect(() => {
      if (!android || (anchorIndex === undefined && !hasAndroidAnchor.current)) return
      const enabled = anchorIndex !== undefined
      __peachCall(
        'scrollAnchor',
        scroll.current!.node,
        enabled ? content.current!.node : 0,
        anchorIndex ?? 0,
        anchorThreshold ?? -1,
      )
      hasAndroidAnchor.current = enabled
    }, [android, anchorIndex, anchorThreshold])
    const { nativeContentInsets, automaticInsets } = useScrollInsets(
      process.env.VXRN_PLATFORM === 'ios',
      props,
      horizontal,
      scroll,
      content,
    )
    useLayoutEffect(() => {
      frameHandlers.current = {
        viewport(frame) {
          viewport.current = { width: frame.width, height: frame.height }
          props.onLayout?.(nativeLayoutEvent(scroll.current, frame))
        },
        content({ width, height }) {
          if (
            width === contentSize.current.width &&
            height === contentSize.current.height
          )
            return
          contentSize.current = { width, height }
          props.onContentSizeChange?.(width, height)
        },
      }
      return () => {
        frameHandlers.current = null
      }
    })
    useImperativeHandle(ref, () => ({
      scrollTo(options, deprecatedX, deprecatedAnimated) {
        const node = scroll.current?.node
        if (node === undefined) return
        const [x, y, animated] =
          typeof options === 'number'
            ? [deprecatedX, options, deprecatedAnimated]
            : [options?.x, options?.y, options?.animated]
        __peachCall('scrollTo', node, x || 0, y || 0, animated === false ? 0 : 1)
      },
      scrollToEnd(options) {
        const node = scroll.current?.node
        if (node !== undefined)
          __peachCall(
            'scrollToEnd',
            node,
            options?.animated === false ? 0 : 1,
            Number(horizontal),
          )
      },
      flashScrollIndicators() {
        const node = scroll.current?.node
        if (node !== undefined) __peachCall('flashScrollIndicators', node)
      },
      getScrollableNode: () => findNodeHandle(scroll.current),
      getInnerViewNode: () => findNodeHandle(content.current),
      getNativeScrollRef: () => scroll.current,
    }))
    const refresh = android ? androidScrollRefresh(props, horizontal) : undefined
    const record = scrollProps(refresh?.props ?? props)
    record.adjustedInset = {
      top: record.adjustedInset.top + automaticInsets.top,
      right: record.adjustedInset.right + automaticInsets.right,
      bottom: record.adjustedInset.bottom + automaticInsets.bottom,
      left: record.adjustedInset.left + automaticInsets.left,
    }
    // RCTScrollViewComponentView admits a frame before the event reaches either listener.
    const requested = props.scrollEventThrottle ?? 0
    const throttle =
      android || requested > 1000 / 60 ? requested : requested < 0 ? Infinity : 0
    const onScroll = (event: PeachScrollEvent) => {
      const moved = event.phase === ScrollPhase.moved
      const throttled =
        moved &&
        lastScroll.current !== null &&
        event.timeMs - lastScroll.current <= throttle
      if (throttled && !android) return
      if (!throttled) lastScroll.current = moved ? event.timeMs : null
      const target = scroll.current
      const name = SCROLL_EVENTS[event.phase]
      const nativeEvent: NativeScrollEvent = {
        contentOffset: { ...event.offset },
        contentSize: { ...contentSize.current },
        layoutMeasurement: { ...viewport.current },
        contentInset: { ...(nativeContentInsets.current ?? record.adjustedInset) },
        zoomScale: 1,
      }
      if (event.phase === ScrollPhase.dragEnded)
        nativeEvent.velocity = { x: event.velocity.x / 1000, y: event.velocity.y / 1000 }
      if (target) dispatchAnimatedEvent(target, name, nativeEvent)
      if (!throttled) props[name]?.({ nativeEvent, target })
    }
    const view = (
      <CoreScroll
        {...responder}
        ref={scroll}
        accessibility={nativeAccessibility(props)}
        scroll={record}
        rnStyle={[
          horizontal ? BASE_HORIZONTAL : BASE_VERTICAL,
          refresh ? refresh.props.style : props.style,
          props.pointerEvents === undefined
            ? undefined
            : { pointerEvents: props.pointerEvents },
        ]}
        onScroll={
          animatedEvents ||
          props.onScroll ||
          props.onScrollBeginDrag ||
          props.onScrollEndDrag ||
          props.onMomentumScrollBegin ||
          props.onMomentumScrollEnd ||
          props.onScrollToTop
            ? onScroll
            : undefined
        }
        onFrame={({ frame }) => frameHandlers.current?.viewport(frame)}
      >
        {props.refreshControl}
        <Box
          ref={content}
          rnStyle={[horizontal && CONTENT_HORIZONTAL, props.contentContainerStyle]}
          onFrame={({ frame }) => frameHandlers.current?.content(frame)}
        >
          <ScrollViewContext.Provider value={horizontal ? HORIZONTAL : VERTICAL}>
            {!horizontal && props.stickyHeaderIndices?.length ? (
              <StickyHeaders
                indices={props.stickyHeaderIndices}
                inset={props.contentInset?.top ?? 0}
                scroll={scroll}
              >
                {props.children}
              </StickyHeaders>
            ) : (
              props.children
            )}
          </ScrollViewContext.Provider>
        </Box>
      </CoreScroll>
    )
    return refresh ? refresh.wrap(BASE_VERTICAL, view) : view
  }),
  { Context: ScrollViewContext },
)
