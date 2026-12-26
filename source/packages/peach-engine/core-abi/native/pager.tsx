import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainerHost } from '@one/runtime/ios/native-container'
import { registerCommands } from '@one/runtime/native/commands'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeView } from '@one/runtime/native/view'
import {
  dispatchAnimatedEvent,
  observeAnimatedEvents,
} from '@one/runtime/react-native/reanimated-events'
import { Personality } from '@one/runtime/web/coreContract'
import {
  Children,
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type ComponentProps,
} from 'react'
import type Pager from '../../../one-v3/src/platform/specs/OneNativePagerNativeComponent.native'
import type { NativeContainer as ReactNativeContainer } from '../react-native/native-container'
import type { PeachInstance } from '@one/runtime/web/react-client'

const NativeContainer: typeof ReactNativeContainer = NativeContainerHost

type Controller = { send(spec: ContainerRecord): void }
const OVER_SCROLL_MODES = ['auto', 'always', 'never'] as const
type PagerEvent = 'onPageScroll' | 'onPageSelected' | 'onPageScrollStateChanged'
type PagerProps = Omit<ComponentProps<typeof Pager>, PagerEvent> & {
  [Event in PagerEvent]?: (event: { nativeEvent: Record<string, unknown> }) => void
}
export const NativePager = forwardRef<PeachInstance, PagerProps>(function NativePager(
  {
    children,
    initialPage: initial,
    scrollEnabled,
    orientation,
    layoutDirection,
    pageMargin,
    overdrag,
    offscreenPageLimit,
    overScrollMode,
    keyboardDismissMode,
    edgeSwipeWidth,
    onPageScroll,
    onPageSelected,
    onPageScrollStateChanged,
    ...viewProps
  },
  ref,
) {
  const initialPage = initial ?? 0
  const instance = useRef<PeachInstance>(null)
  const controller = useRef<Controller>(null)
  const [selected, setSelected] = useState(initialPage)
  const [animatedEvents, setAnimatedEvents] = useState(false)
  useLayoutEffect(() => observeAnimatedEvents(instance.current!, setAnimatedEvents), [])
  const nativePageHitGeometry = globalThis.peachDevice.personality === Personality.android
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    const node = instance.current!.node
    function send(name: string, value: unknown) {
      __peachCall('containerCommand', node, name, JSON.stringify({ value }))
    }
    return registerCommands(node, {
      setPage: (index) => send('setPage', index),
      setPageWithoutAnimation: (index) => send('setPageWithoutAnimation', index),
      setScrollEnabledImperatively: (enabled) =>
        send('setScrollEnabledImperatively', enabled),
    })
  }, [])
  // pager_record.h
  useLayoutEffect(() =>
    controller.current!.send(
      new ContainerRecord(ContainerKind.pager)
        .number(initialPage)
        .flag(scrollEnabled ?? true)
        .flag(orientation === 'vertical')
        .flag(layoutDirection === 'rtl')
        .number(pageMargin ?? 0)
        .flag(overdrag ?? false)
        .optionalNumber(offscreenPageLimit)
        .choice(OVER_SCROLL_MODES, overScrollMode)
        .flag(keyboardDismissMode === 'on-drag')
        .flag(animatedEvents || onPageScroll !== undefined),
    ),
  )
  useLayoutEffect(() => {
    if (!instance.current || globalThis.peachDevice.personality === Personality.android)
      return
    __peachCall(
      'containerCommand',
      instance.current.node,
      'setEdgeSwipeWidth',
      JSON.stringify({ value: edgeSwipeWidth ?? 0 }),
    )
  }, [edgeSwipeWidth])
  const handlers = { onPageScroll, onPageSelected, onPageScrollStateChanged }
  return (
    <NativeContainer
      {...viewProps}
      kind="pager"
      controller={controller}
      ref={instance}
      onEvent={({ event, payload }) => {
        dispatchAnimatedEvent(instance.current!, event, payload)
        if (event === 'onPageSelected' && typeof payload.position === 'number')
          setSelected(payload.position)
        if (
          event === 'onPageScroll' ||
          event === 'onPageSelected' ||
          event === 'onPageScrollStateChanged'
        )
          handlers[event]?.({ nativeEvent: payload })
      }}
    >
      {Children.map(children, (child, index) => (
        <NativeView
          accessibilityElementsHidden={index !== selected}
          style={{
            position: 'absolute',
            width: '100%',
            height: '100%',
            pointerEvents:
              nativePageHitGeometry || index === selected ? 'box-none' : 'none',
          }}
        >
          {child}
        </NativeView>
      ))}
    </NativeContainer>
  )
})
