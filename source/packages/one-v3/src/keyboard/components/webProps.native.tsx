import { Children, isValidElement, type ComponentProps, type ComponentType } from 'react'
import { nativeViewProps, type WebViewProps } from '../../platform/viewAttributes'
import * as bindings from '../bindings.native'
import * as native from './index'
import type * as nativeViewTypes from '../typings/views.native'
import type NativeButton from './KeyboardToolbar/Button.native'

export type ClippingScrollViewProps =
  WebViewProps<nativeViewTypes.ClippingScrollViewProps>
export type KeyboardBackgroundViewProps =
  WebViewProps<nativeViewTypes.KeyboardBackgroundViewProps>
export type KeyboardGestureAreaProps =
  WebViewProps<nativeViewTypes.KeyboardGestureAreaProps>

export function ClippingScrollView(
  props: WebViewProps<ComponentProps<typeof bindings.ClippingScrollView>>,
) {
  return <bindings.ClippingScrollView {...nativeViewProps(props)} />
}

export function KeyboardBackgroundView(
  props: WebViewProps<ComponentProps<typeof bindings.KeyboardBackgroundView>>,
) {
  return <bindings.KeyboardBackgroundView {...nativeViewProps(props)} />
}

export function KeyboardControllerView(
  props: WebViewProps<ComponentProps<typeof bindings.KeyboardControllerView>>,
) {
  return <bindings.KeyboardControllerView {...nativeViewProps(props)} />
}

export function KeyboardGestureArea(
  props: WebViewProps<ComponentProps<typeof bindings.KeyboardGestureArea>>,
) {
  return <bindings.KeyboardGestureArea {...nativeViewProps(props)} />
}

export type KeyboardAvoidingViewProps = WebViewProps<native.KeyboardAvoidingViewProps>
export type KeyboardAwareScrollViewProps =
  WebViewProps<native.KeyboardAwareScrollViewProps>
export type KeyboardChatScrollViewProps = WebViewProps<native.KeyboardChatScrollViewProps>
export type KeyboardEffectsProps = WebViewProps<native.KeyboardEffectsProps>
export type KeyboardStickyViewProps = WebViewProps<native.KeyboardStickyViewProps>

export function KeyboardAvoidingView(
  props: WebViewProps<ComponentProps<typeof native.KeyboardAvoidingView>>,
) {
  return <native.KeyboardAvoidingView {...nativeViewProps(props)} />
}

export function KeyboardAwareScrollView(
  props: WebViewProps<ComponentProps<typeof native.KeyboardAwareScrollView>>,
) {
  return <native.KeyboardAwareScrollView {...nativeViewProps(props)} />
}

export function KeyboardChatScrollView(
  props: WebViewProps<ComponentProps<typeof native.KeyboardChatScrollView>>,
) {
  return <native.KeyboardChatScrollView {...nativeViewProps(props)} />
}

export function KeyboardEffects(props: KeyboardEffectsProps) {
  return <native.KeyboardEffects {...nativeViewProps(props)} />
}

export function KeyboardStickyView(
  props: WebViewProps<ComponentProps<typeof native.KeyboardStickyView>>,
) {
  return <native.KeyboardStickyView {...nativeViewProps(props)} />
}

const NativeToolbar = native.KeyboardToolbar
type NativeButtonProps = ComponentProps<NonNullable<typeof NativeButton>>
type ToolbarButtonProps = Omit<
  NativeButtonProps,
  'accessibilityLabel' | 'accessibilityHint' | 'testID' | 'onPress'
> & {
  'aria-label': string
  'aria-description': string
  'data-testid': string
  onClick: NativeButtonProps['onPress']
}
type ToolbarButton = (
  props: ToolbarButtonProps,
) => ReturnType<NonNullable<typeof NativeButton>>

const nativeButtons = new WeakMap<ToolbarButton, NonNullable<typeof NativeButton>>()

function nativeButton(Button: ToolbarButton | undefined) {
  if (!Button) return undefined
  const existing = nativeButtons.get(Button)
  if (existing) return existing
  const Wrapped = ({
    accessibilityLabel,
    accessibilityHint,
    testID,
    onPress,
    ...props
  }: NativeButtonProps) => (
    <Button
      {...props}
      aria-label={accessibilityLabel}
      aria-description={accessibilityHint}
      data-testid={testID}
      onClick={onPress}
    />
  )
  nativeButtons.set(Button, Wrapped)
  return Wrapped
}

type NativeSlotProps = ComponentProps<typeof NativeToolbar.Prev> &
  ComponentProps<typeof NativeToolbar.Done>

type SlotProps<Props extends NativeSlotProps> = Omit<
  Props,
  'onPress' | 'testID' | 'button'
> & {
  onClick?: Props['onPress']
  'data-testid'?: string
  button?: ToolbarButton
}

function toolbarSlot<Props extends NativeSlotProps>(
  Component: ComponentType<Props> & ComponentType<NativeSlotProps>,
) {
  const NativeSlot: ComponentType<NativeSlotProps> = Component
  function toNative(props: SlotProps<NativeSlotProps>) {
    const { onClick, 'data-testid': testID, button, ...rest } = props
    return (
      <NativeSlot
        {...rest}
        onPress={onClick}
        testID={testID}
        button={nativeButton(button)}
      />
    )
  }
  function Slot(props: SlotProps<Props>) {
    return toNative(props)
  }
  return Object.assign(Slot, { toNative })
}

const Prev = toolbarSlot(NativeToolbar.Prev)
const Next = toolbarSlot(NativeToolbar.Next)
const Done = toolbarSlot(NativeToolbar.Done)

function Content(props: WebViewProps<ComponentProps<typeof NativeToolbar.Content>>) {
  return <NativeToolbar.Content {...nativeViewProps(props)} />
}

function Group(props: WebViewProps<ComponentProps<typeof NativeToolbar.Group>>) {
  return <NativeToolbar.Group {...nativeViewProps(props)} />
}

export type KeyboardToolbarProps = WebViewProps<
  Omit<native.KeyboardToolbarProps, 'button'>
> & {
  button?: ToolbarButton
}

function Toolbar({ button, children, ...props }: KeyboardToolbarProps) {
  const content = Children.map(children, (child) => {
    if (!isValidElement(child)) return child
    const slot = [Prev, Next, Done].find((component) => child.type === component)
    if (slot && isValidElement<SlotProps<NativeSlotProps>>(child)) {
      return slot.toNative(child.props)
    }
    if (child.type === Content && isValidElement<ComponentProps<typeof Content>>(child)) {
      return <NativeToolbar.Content {...nativeViewProps(child.props)} />
    }
    return child
  })
  return (
    <NativeToolbar {...nativeViewProps(props)} button={nativeButton(button)}>
      {content}
    </NativeToolbar>
  )
}

export const KeyboardToolbar = Object.assign(Toolbar, {
  Background: NativeToolbar.Background,
  Content,
  Prev,
  Next,
  Done,
  Group,
})
