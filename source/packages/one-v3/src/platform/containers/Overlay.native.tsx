import { Children, isValidElement, useReducer } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  useAssertGreedyContentBounded,
} from '../containerShared.native'
import { zStackAlignments } from '../generated/containerTypes'
import { validSDKEventValue } from '../generated/swiftStyleNative.native'
import {
  viewSlotArguments,
  viewSlotAvailability,
  viewSlotEvents,
} from '../generated/viewSlots'
import NativeOverlayContent from '../specs/OneNativeOverlayContentNativeComponent.native'
import NativeOverlay from '../specs/OneNativeOverlayNativeComponent.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import type { OverlayContentProps, OverlayProps, ViewSlotProps } from '../groupTypes'

export function OverlayContent({ children, style, ...props }: OverlayContentProps) {
  assertOneNativeChildren(children, 'iOS.Overlay.Content')
  return (
    <NativeOverlayContent {...props} style={style}>
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlayContent>
  )
}

function OverlayFn({ alignment = 'center', children, style, ...props }: OverlayProps) {
  if (!zStackAlignments.includes(alignment))
    throw new Error(`iOS.Overlay alignment must be one of ${zStackAlignments.join(', ')}`)
  const markers = Children.toArray(children).filter(
    (child) => isValidElement(child) && child.type === OverlayContent,
  )
  if (markers.length > 1)
    throw new Error('iOS.Overlay takes a single Overlay.Content child')
  assertOneNativeChildren(children, 'iOS.Overlay')
  useAssertGreedyContentBounded(children, style, 'iOS.Overlay')
  return (
    <NativeOverlay
      {...props}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment={alignment}
      slotName=""
      slotValues="[]"
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlay>
  )
}

export const Overlay = Object.assign(OverlayFn, { Content: OverlayContent })

function slotOption(options: unknown, field: string): unknown {
  return options !== null && typeof options === 'object'
    ? Reflect.get(options, field)
    : undefined
}

function slotBinding(value: unknown) {
  if (
    value !== null &&
    typeof value === 'object' &&
    'value' in value &&
    'onChange' in value &&
    typeof value.onChange === 'function'
  )
    return { value: value.value, onChange: value.onChange.bind(value) }
}

function ViewSlotFn({ name, options, children, style, ...props }: ViewSlotProps) {
  if (!Object.hasOwn(viewSlotAvailability, name))
    throw new Error(`unknown iOS.ViewSlot: ${name}`)
  if (swiftSystemVersion() < viewSlotAvailability[name])
    throw new Error(
      `iOS.ViewSlot ${name} requires iOS ${viewSlotAvailability[name]} or later`,
    )
  const markers = Children.toArray(children).filter(
    (child) => isValidElement(child) && child.type === OverlayContent,
  )
  if (markers.length !== 1)
    throw new Error('iOS.ViewSlot takes one ViewSlot.Content child')
  assertOneNativeChildren(children, 'iOS.ViewSlot')
  useAssertGreedyContentBounded(children, style, 'iOS.ViewSlot')
  const preferenceEvent = Object.hasOwn(viewSlotEvents, name)
    ? viewSlotEvents[name]
    : undefined
  const onValue = slotOption(options, 'onValue')
  if (preferenceEvent && typeof onValue !== 'function')
    throw new Error(`iOS.ViewSlot ${name}.onValue must be a callback`)
  const [acknowledged, acknowledge] = useReducer((count: number) => count + 1, 0)
  const values = viewSlotArguments[name].map((argument) => {
    const value = slotOption(options, argument.field)
    // absent optionals encode as null so zero and false stay distinct from omission.
    if (value === undefined && 'optional' in argument && argument.optional) return null
    if (argument.kind === 'bindingBoolean' || argument.kind === 'bindingString') {
      const binding = slotBinding(value)
      if (
        !binding ||
        typeof binding.value !==
          (argument.kind === 'bindingBoolean' ? 'boolean' : 'string')
      )
        throw new Error(
          `iOS.ViewSlot ${name}.${argument.field} must be a ${argument.kind === 'bindingBoolean' ? 'boolean' : 'string'} binding`,
        )
      return String(binding.value)
    }
    if (argument.kind === 'boolean') {
      if (typeof value !== 'boolean')
        throw new Error(`iOS.ViewSlot ${name}.${argument.field} must be a boolean`)
      return String(value)
    }
    if (argument.kind === 'number') {
      if (
        typeof value !== 'number' ||
        !Number.isFinite(value) ||
        ('type' in argument &&
          argument.type.replace(/\?$/, '') === 'Swift.Int' &&
          !Number.isSafeInteger(value))
      )
        throw new Error(`iOS.ViewSlot ${name}.${argument.field} must be a number`)
      return String(value)
    }
    if (argument.kind === 'string') {
      if (typeof value !== 'string')
        throw new Error(`iOS.ViewSlot ${name}.${argument.field} must be a string`)
      return value
    }
    if (typeof value !== 'string' || !Object.hasOwn(argument.cases, value))
      throw new Error(
        `iOS.ViewSlot ${name}.${argument.field} must be a declared SDK case`,
      )
    const availability: unknown = Reflect.get(argument.cases, value)
    if (typeof availability === 'number' && swiftSystemVersion() < availability)
      throw new Error(
        `iOS.ViewSlot ${name}.${argument.field}=${value} is unavailable on this iOS version`,
      )
    return value
  })
  const argument = viewSlotArguments[name].find(
    (item) => item.kind === 'bindingBoolean' || item.kind === 'bindingString',
  )
  // a controlled presentation can decline dismissal without changing its value
  if (argument?.kind === 'bindingBoolean') values.push(String(acknowledged))
  return (
    <NativeOverlay
      {...props}
      style={[{ alignSelf: 'stretch' }, style]}
      alignment="center"
      slotName={name}
      slotValues={JSON.stringify(values)}
      onNativeSDKEvent={({ nativeEvent }) => {
        if (nativeEvent.name !== name)
          throw new Error(`iOS.ViewSlot ${name} emitted an invalid binding event`)
        if (preferenceEvent) {
          let value: unknown
          try {
            value = JSON.parse(nativeEvent.value)
          } catch {
            throw new Error(`iOS.ViewSlot ${name} emitted an invalid preference value`)
          }
          if (!validSDKEventValue(value, preferenceEvent))
            throw new Error(`iOS.ViewSlot ${name} emitted an invalid preference value`)
          if (typeof onValue === 'function') Reflect.apply(onValue, options, [value])
          return
        }
        if (!argument) throw new Error(`iOS.ViewSlot ${name} emitted an unexpected event`)
        const binding = slotBinding(slotOption(options, argument.field))
        if (!binding)
          throw new Error(`iOS.ViewSlot ${name} emitted an invalid binding event`)
        if (argument.kind === 'bindingBoolean') {
          if (nativeEvent.value !== 'true' && nativeEvent.value !== 'false')
            throw new Error(`iOS.ViewSlot ${name} emitted an invalid boolean binding`)
          binding.onChange(nativeEvent.value === 'true')
          acknowledge()
        } else {
          binding.onChange(nativeEvent.value)
        }
      }}
    >
      <InsideContainer value={true}>{children}</InsideContainer>
    </NativeOverlay>
  )
}

export const ViewSlot = Object.assign(ViewSlotFn, { Content: OverlayContent })
