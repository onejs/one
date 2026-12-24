import { useLayoutEffect, useRef, useState, type RefObject } from 'react'
import { tagForInstance } from '../native/tags'
import type {
  ScrollInsetOptions,
  Insets,
} from '../../../one-v3/src/platform/scrollInsetTypes'
import type {} from '../native/hostCallContract'
import type { PeachInstance } from '../web/react-client'

const INSET_ADJUSTMENTS = { automatic: 0, scrollableAxes: 1, never: 2, always: 3 }
const KEYBOARD_DISMISS_MODES = { none: 0, 'on-drag': 1, interactive: 2 }
const INDICATOR_STYLES = { default: 0, black: 1, white: 2 }

const insetHandlers = new Map<number, (insets: Insets, raw?: boolean) => void>()
declare global {
  var peachScrollInsetsChanged: (node: string, insets: Insets, raw?: boolean) => void
}
globalThis.peachScrollInsetsChanged = (node, insets, raw) =>
  insetHandlers.get(Number(node))?.(insets, raw)

export function useScrollInsets(
  enabled: boolean,
  props: ScrollInsetOptions & { scrollEventThrottle?: number },
  horizontal: boolean,
  scroll: RefObject<PeachInstance | null>,
  content: RefObject<PeachInstance | null>,
  hostOptions?: { usesNativeTouchCancellation: boolean; reportsOneScroll: boolean },
) {
  const nativeContentInsets = useRef<Insets | undefined>(undefined)
  const [automaticInsets, setAutomaticInsets] = useState<Insets>({
    top: 0,
    right: 0,
    bottom: 0,
    left: 0,
  })
  const insetAdjustment =
    INSET_ADJUSTMENTS[props.contentInsetAdjustmentBehavior ?? 'never']
  if (typeof insetAdjustment !== 'number')
    throw new Error('invalid content inset adjustment behavior')
  const indicatorInsets = props.scrollIndicatorInsets
  const anchor = props.maintainVisibleContentPosition
  const nativeOptions = JSON.stringify({
    ...hostOptions,
    automaticallyAdjustKeyboardInsets: props.automaticallyAdjustKeyboardInsets ?? false,
    keyboardDismissMode: KEYBOARD_DISMISS_MODES[props.keyboardDismissMode ?? 'none'],
    scrollsToTop: props.scrollsToTop ?? true,
    scrollEventThrottle: hostOptions?.reportsOneScroll
      ? props.scrollEventThrottle
      : undefined,
    showsHorizontalScrollIndicator: props.showsHorizontalScrollIndicator ?? true,
    showsVerticalScrollIndicator: props.showsVerticalScrollIndicator ?? true,
    automaticallyAdjustsScrollIndicatorInsets:
      props.automaticallyAdjustsScrollIndicatorInsets ?? true,
    indicatorStyle: INDICATOR_STYLES[props.indicatorStyle ?? 'default'],
    contentInsetTop: props.contentInset?.top ?? 0,
    edgeEffects: props.edgeEffects,
    startsAtEnd: props.startsAtEnd,
    maintainVisibleContentPosition: anchor
      ? {
          minIndexForVisible: anchor.minIndexForVisible,
          autoscrollToTopThreshold: anchor.autoscrollToTopThreshold ?? undefined,
        }
      : undefined,
    scrollIndicatorInsets: {
      top: indicatorInsets?.top ?? 0,
      left: indicatorInsets?.left ?? 0,
      bottom: indicatorInsets?.bottom ?? 0,
      right: indicatorInsets?.right ?? 0,
    },
  })
  const bounces = Number(props.alwaysBounceVertical ?? !horizontal)
  useLayoutEffect(() => {
    if (!enabled) return
    const node = scroll.current!.node
    insetHandlers.set(node, (insets, raw) => {
      if (raw) nativeContentInsets.current = insets
      else setAutomaticInsets(insets)
    })
    return () => {
      insetHandlers.delete(node)
    }
  }, [enabled])
  useLayoutEffect(() => {
    if (!enabled) return
    const scrollInstance = scroll.current
    const contentInstance = content.current
    if (!scrollInstance || !contentInstance) return
    __peachCall(
      'scrollInsetAdjustment',
      scrollInstance.node,
      insetAdjustment,
      bounces,
      tagForInstance(scrollInstance) ?? 0,
      nativeOptions,
      contentInstance.node,
    )
  }, [enabled, scroll, content, insetAdjustment, bounces, nativeOptions])
  return { nativeContentInsets, automaticInsets }
}
