import {
  forwardRef,
  useImperativeHandle,
  useRef,
  type PropsWithoutRef,
  type ReactNode,
  type RefObject,
} from 'react'
import { motionBindings, type StyleBinding } from '../value/client'
import { Box, NativeLeaf, type BoxProps, type PeachInstance } from '../web/react-client'
import { rnHiddenDisplay } from '../web/rn-inline-style'
import {
  nativeAccessibility,
  accessibilityAction,
  type NativeAccessibilityProps,
} from './accessibility'
import { nativeRef } from './ref'
import { tagForInstance } from './tags'
import type { PeachRect } from '../web/coreContract'
type HostViewProps = NativeAccessibilityProps &
  Pick<
    BoxProps,
    'focusInert' | 'pressKeepsFocus' | 'hiddenDisplay' | 'nativeContainer'
  > & {
    children?: ReactNode
    style?: unknown
    __peachHiddenStyle?: unknown
    pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only'
    onLayout?(event: {
      target: PeachInstance | null
      currentTarget: PeachInstance | null
      nativeEvent: { layout: { x: number; y: number; width: number; height: number } }
    }): void
    styleBindings?: readonly StyleBinding[]
    leaf?: boolean
    focusable?: boolean
    motion?: unknown
    nativeBackgroundAndroid?: unknown
    nativeForegroundAndroid?: unknown
    collapsable?: boolean
  }
type UseViewBehavior<Props> = (
  props: PropsWithoutRef<Props>,
  instance: RefObject<PeachInstance | null>,
) => Pick<BoxProps, 'onTouch' | 'recognizer'> | undefined

export function nativeLayoutEvent<Target>(target: Target, layout: PeachRect) {
  // KeyboardAvoidingView persists every layout event
  return { target, currentTarget: target, nativeEvent: { layout }, persist() {} }
}

export function createNativeView<Props extends HostViewProps>(
  useViewBehavior: UseViewBehavior<Props>,
) {
  return forwardRef<unknown, Props>(function NativeView(props, ref) {
    const instance = useRef<PeachInstance>(null)
    const behavior = useViewBehavior(props, instance)
    const desktopPressable =
      (process.env.VXRN_PLATFORM === 'macos' ||
        process.env.VXRN_PLATFORM === 'linux' ||
        process.env.VXRN_PLATFORM === 'windows') &&
      props.focusable !== false &&
      typeof props.onClick === 'function'
    const accessibility = nativeAccessibility({
      ...props,
      accessible: props.accessible ?? (desktopPressable ? true : undefined),
      shouldGroupAccessibilityChildren: props.shouldGroupAccessibilityChildren ?? true,
    })
    const onClick: unknown = props.onClick
    const clickAction = accessibility.actions?.length ?? 0
    const activate =
      process.env.VXRN_PLATFORM === 'android' &&
      typeof onClick === 'function' &&
      props.focusable !== false &&
      !accessibility.actions?.some((action) => action.name === 'activate')
        ? onClick
        : undefined
    if (activate) {
      accessibility.actions = [...(accessibility.actions ?? []), { name: 'activate' }]
    }
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    const rnStyle =
      props.pointerEvents === undefined
        ? props.style
        : [props.style, { pointerEvents: props.pointerEvents }]
    const styleBindings = withMotion(props.styleBindings, props.motion)
    const host: Omit<BoxProps, 'children'> = {
      ref: instance,
      ...behavior,
      focusInert: props.focusInert,
      pressKeepsFocus: props.pressKeepsFocus,
      hiddenDisplay: props.hiddenDisplay ?? rnHiddenDisplay(props.__peachHiddenStyle),
      accessibility,
      nativeContainer: props.nativeContainer,
      onAccessibilityAction: (event) => {
        if (!activate || event.action !== clickAction) {
          accessibilityAction(props, event.action, instance.current)
          return
        }
        const target = instance.current && tagForInstance(instance.current)
        if (target !== null) {
          activate({
            nativeEvent: {},
            target,
            currentTarget: target,
            preventDefault() {},
            stopPropagation() {},
            persist() {},
          })
        }
      },
      rnStyle,
      styleBindings,
      onFrame: props.onLayout
        ? ({ frame }) => props.onLayout?.(nativeLayoutEvent(instance.current, frame))
        : undefined,
    }
    return props.leaf ? <NativeLeaf {...host} /> : <Box {...host}>{props.children}</Box>
  })
}

function withMotion(
  bindings: readonly StyleBinding[] | undefined,
  motion: unknown,
): readonly StyleBinding[] | undefined {
  const extra = motionBindings(motion)
  if (!extra) return bindings
  return bindings ? [...bindings, ...extra] : extra
}
