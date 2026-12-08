import { configureControl } from '@one/runtime/core/ios/dom-controls'
import { swiftUILayout } from '@one/runtime/core/ios/swift-ui-layout'
import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { NativeSafeAreaProviderHost as NativeSafeAreaProvider } from '@one/runtime/ios/native-safe-area'
import { swiftUIRecord } from '@one/runtime/ios/swift-ui-record'
import { nativeAccessibility } from '@one/runtime/native/accessibility'
import { registerCommands } from '@one/runtime/native/commands'
import { NativeView } from '@one/runtime/native/view'
import {
  bindNumber,
  bindStyle,
  Value,
  type StyleBinding,
} from '@one/runtime/value/client'
import { style as coreStyle } from '@one/runtime/web/client'
import { PeachInstance } from '@one/runtime/web/react-client'
import {
  Children,
  createContext,
  forwardRef,
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type Dispatch,
  type SetStateAction,
} from 'react'
import { swiftColorProps } from './swift-uiContract'
import type { ContainerEvent } from '@one/runtime/ios/container-events'
import type { ViewProps } from '@one/runtime/native/view-props'

type Props = ViewProps & { [name: string]: unknown }
type Size = { width: number; height: number; node: string }
const Content = createContext<{
  bounds: readonly StyleBinding[]
  origin: readonly StyleBinding[]
} | null>(null)
const ContentSize = createContext<Dispatch<SetStateAction<Size | undefined>> | null>(null)

export function configureSwiftUIElement(
  element: unknown,
  control: string,
  swiftStyle: unknown,
  props: object,
) {
  if (!(element instanceof PeachInstance))
    throw new Error(`SwiftUI control ${control} needs a committed element`)
  configureControl(element.node, control, { swiftStyle }, props)
}

function contentFrame(fill: boolean) {
  const x = new Value(0)
  const y = new Value(0)
  const width = new Value<number | undefined>(fill ? undefined : 0)
  const height = new Value<number | undefined>(fill ? undefined : 0)
  const origin = [bindNumber('left', x), bindNumber('top', y)]
  const axis = (name: 'width' | 'height', size: Value<number | undefined>) =>
    bindStyle(name, size, (v) => [
      v === undefined ? coreStyle.percent(name, 100) : coreStyle.point(name, v),
    ])
  const bounds = [...origin, axis('width', width), axis('height', height)]
  return {
    bindings: { origin, bounds },
    update(frameX: number, frameY: number, frameWidth: number, frameHeight: number) {
      x.set(frameX)
      y.set(frameY)
      width.set(frameWidth)
      height.set(frameHeight)
    },
  }
}

function finite(value: unknown, what: string, signed = false) {
  if (typeof value !== 'number' || !Number.isFinite(value) || (!signed && value < 0))
    throw new Error('invalid SwiftUI ' + what)
  return value
}

// One's control of this component name, configured from its props as the host's generated
// glue reads them; events come back under their One event names, and its commands run on
// the host's view
function swiftUIControl(control: string) {
  return forwardRef<PeachInstance, Props>(function SwiftUIControl(props, ref) {
    const instance = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => instance.current!)
    const layout = swiftUILayout(control)
    if (!layout) throw new Error(`SwiftUI control ${control} is not linked`)
    useLayoutEffect(() => {
      const { commands } = layout
      if (!commands.length) return
      const node = instance.current!.node
      return registerCommands(
        node,
        Object.fromEntries(
          commands.map((command) => [
            command,
            (...args: unknown[]) =>
              __peachCall('containerCommand', node, command, JSON.stringify({ args })),
          ]),
        ),
      )
    }, [])
    const { processColor } = useContext(BarAppearanceContext)
    const [frame] = useState(() =>
      contentFrame(control === 'OneNativeTab' && props.kind === 'page'),
    )
    const [width] = useState(() => new Value<number | undefined>(undefined))
    const [widthStyle] = useState(() =>
      bindStyle('minWidth', width, (value) =>
        value === undefined ? [] : [coreStyle.point('minWidth', value)],
      ),
    )
    const [contentSize, setContentSize] = useState<Size>()
    const { children, style } = props
    // a standalone control with no children is a hosted leaf that SwiftUI measures; one
    // composed into another control is laid out by that control instead. a host without a
    // core leaf measurer reports the leaf's measured size as events instead
    const leaf = useContext(Content) === null && Children.toArray(children).length === 0
    const spec: Record<string, unknown> = {}
    for (const [name, value] of Object.entries(props))
      if (typeof value !== 'function')
        spec[name] = swiftColorProps.has(name) ? processColor(value) : value
    const declared = flattenStyleObject(style)
    const record = swiftUIRecord(
      layout.props,
      {
        control,
        intrinsicHeight: !declared || !Object.hasOwn(declared, 'height'),
        boundedHeight: declared?.height != null && declared.height !== 'auto',
        contentSize,
        accessibility: nativeAccessibility(props),
        accessibilityElementsHidden: props.accessibilityElementsHidden,
        swiftStyle: props.swiftStyle,
      },
      spec,
    )
    const onEvent = ({ event, payload }: ContainerEvent) => {
      if (event === 'layout') {
        frame.update(
          finite(payload.x, 'content frame', true),
          finite(payload.y, 'content frame', true),
          finite(payload.width, 'content frame'),
          finite(payload.height, 'content frame'),
        )
      } else if (event === 'intrinsicWidth') {
        width.set(finite(payload.width, 'intrinsic width'))
      } else {
        const listener = props[event]
        if (typeof listener === 'function') listener({ nativeEvent: payload })
      }
    }
    return (
      <NativeView
        ref={instance}
        leaf={leaf}
        onLayout={props.onLayout}
        testID={props.testID}
        nativeContainer={{ kind: 'swiftUI', payload: record, onEvent }}
        styleBindings={
          declared && Object.hasOwn(declared, 'minWidth') ? undefined : [widthStyle]
        }
        style={[
          control === 'OneNativeNavigationSplitViewColumn'
            ? { pointerEvents: 'box-none' }
            : undefined,
          style,
        ]}
      >
        <Content value={frame.bindings}>
          <ContentSize value={setContentSize}>{children}</ContentSize>
        </Content>
      </NativeView>
    )
  })
}

const NativeSwiftContent = forwardRef<PeachInstance, ViewProps>(
  function NativeSwiftContent(props, ref) {
    const frame = useContext(Content)
    if (!frame) throw new Error('SwiftUI content requires a native container')
    const instance = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => instance.current!)
    return (
      <NativeSafeAreaProvider
        {...props}
        ref={instance}
        style={[props.style, { position: 'absolute' }]}
        styleBindings={frame.bounds}
      >
        <Content value={null}>{props.children}</Content>
      </NativeSafeAreaProvider>
    )
  },
)

// a presentation's React content keeps its own laid-out size, which sizes the presentation
const NativeSwiftPresentedContent = forwardRef<PeachInstance, ViewProps>(
  function NativeSwiftPresentedContent(props, ref) {
    const instance = useRef<PeachInstance>(null)
    const frame = useContext(Content)
    const report = useContext(ContentSize)
    if (!frame || !report)
      throw new Error('presented SwiftUI content requires a native container')
    return (
      <NativeView
        {...props}
        ref={(view) => {
          const host = view instanceof PeachInstance ? view : null
          instance.current = host
          if (typeof ref === 'function') return ref(host)
          if (ref) ref.current = host
        }}
        style={[props.style, { position: 'absolute' }]}
        styleBindings={frame.origin}
        onLayout={(event) => {
          const { width, height } = event.nativeEvent.layout
          const node = String(instance.current!.node)
          report((old) =>
            old?.width === width && old.height === height && old.node === node
              ? old
              : { width, height, node },
          )
          props.onLayout?.(event)
        }}
      >
        <Content value={null}>{props.children}</Content>
      </NativeView>
    )
  },
)

function swiftUISlottedControl(control: string) {
  const View = swiftUIControl(control)
  return forwardRef<PeachInstance, Props>(function SwiftUISlottedControl(props, ref) {
    return (
      <View
        {...props}
        ref={ref}
        style={[
          props.style,
          {
            pointerEvents:
              !props.pointerEvents || props.pointerEvents === 'auto'
                ? 'box-none'
                : props.pointerEvents,
          },
        ]}
      >
        <NativeSwiftContent style={{ pointerEvents: props.pointerEvents }}>
          {props.children}
        </NativeSwiftContent>
      </View>
    )
  })
}

const Slot = swiftUIControl('OneNativeContainerSlot')
const NativeSwiftSlot = forwardRef<PeachInstance, Props>(
  function NativeSwiftSlot(props, ref) {
    return (
      <Slot {...props} ref={ref}>
        <NativeSwiftContent>{props.children}</NativeSwiftContent>
      </Slot>
    )
  },
)

const UIKitContent = swiftUIControl('OneNativeContent')
const NativeUIKitContent = forwardRef<PeachInstance, Props>(
  function NativeUIKitContent(props, ref) {
    return (
      <UIKitContent
        {...props}
        ref={ref}
        style={{ position: 'absolute', width: 0, height: 0, pointerEvents: 'box-none' }}
      >
        <NativeView style={{ position: 'absolute' }}>
          <Content value={null}>{props.children}</Content>
        </NativeView>
      </UIKitContent>
    )
  },
)

export const NativeSystemDialog = swiftUIControl('PeachSystemDialog')
export const NativeSystemSlider = swiftUIControl('OneNativeSystemSlider')
export const NativeSystemDatePicker = swiftUIControl('OneNativeSystemDatePicker')

const controls = new Map<string, ReturnType<typeof swiftUISlottedControl>>([
  ['OneNativeTab', swiftUISlottedControl('OneNativeTab')],
  ['OneNativeArrangementSlot', swiftUISlottedControl('OneNativeArrangementSlot')],
  ['OneNativeContainerSlot', NativeSwiftSlot],
  ['OneNativeContent', NativeUIKitContent],
  ['OneNativeNavigationStackContent', NativeSwiftContent],
  ['OneNativePopoverContent', NativeSwiftPresentedContent],
])

export function swiftControl(name: string) {
  let control = controls.get(name)
  if (!control && swiftUILayout(name)) {
    control = swiftUIControl(name)
    controls.set(name, control)
  }
  return control
}
