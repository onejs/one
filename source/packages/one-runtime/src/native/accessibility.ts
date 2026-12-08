import {
  AccessibilityAction,
  AccessibilityFlag as Flag,
  AccessibilityRole as Role,
  type AccessibilityProps,
} from '../web/coreContract'
import { tagForInstance } from './tags'
import type { PeachInstance } from '../web/react-client'

type AccessibilityEvent = {
  target?: number | object
  currentTarget?: number | object
  nativeEvent: { target?: number | string }
}

type BivariantHandler<Event> = {
  bivarianceHack(event: Event): void
}['bivarianceHack']

export type NativeAccessibilityProps = {
  accessible?: boolean
  accessibilityLabel?: string
  accessibilityHint?: string
  accessibilityLanguage?: string
  accessibilityRole?: string
  role?: string
  accessibilityState?: {
    disabled?: boolean
    selected?: boolean
    checked?: boolean | 'mixed'
    busy?: boolean
    expanded?: boolean
  }
  accessibilityValue?: { text?: string; min?: number; max?: number; now?: number }
  accessibilityElementsHidden?: boolean
  accessibilityViewIsModal?: boolean
  accessibilityIgnoresInvertColors?: boolean
  accessibilityRespondsToUserInteraction?: boolean
  accessibilityShowsLargeContentViewer?: boolean
  accessibilityLargeContentTitle?: string
  experimental_accessibilityOrder?: readonly string[]
  shouldGroupAccessibilityChildren?: boolean
  accessibilityActions?: readonly { name: string; label?: string }[]
  onAccessibilityAction?: BivariantHandler<{ nativeEvent: { actionName: string } }>
  onAccessibilityTap?: BivariantHandler<AccessibilityEvent>
  onAccessibilityEscape?: BivariantHandler<AccessibilityEvent>
  onMagicTap?: BivariantHandler<AccessibilityEvent>
  onClick?: BivariantHandler<AccessibilityEvent>
  importantForAccessibility?: string
  testID?: string
  nativeID?: string
}
const roles = new Map<string, number>([
  ['button', Role.button],
  ['togglebutton', Role.button],
  ['link', Role.link],
  ['image', Role.image],
  ['img', Role.image],
  ['imagebutton', Role.imageButton],
  ['text', Role.text],
  ['header', Role.header],
  ['heading', Role.header],
  ['search', Role.search],
  ['adjustable', Role.adjustable],
  ['switch', Role.switch],
  ['keyboardkey', Role.keyboardKey],
  ['key', Role.keyboardKey],
  ['tab', Role.tab],
  ['tabbar', Role.tabBar],
  ['summary', Role.summary],
  ['checkbox', Role.checkbox],
  ['radio', Role.radio],
  ['progressbar', Role.progressBar],
])
export function nativeAccessibility(props: NativeAccessibilityProps): AccessibilityProps {
  const state = props.accessibilityState
  const value = props.accessibilityValue
  const role =
    roles.get(
      props.role && props.role !== 'none' ? props.role : (props.accessibilityRole ?? ''),
    ) ?? 0
  const range =
    value?.min != null && value.max != null && value.now != null
      ? ([value.min, value.max, value.now] satisfies AccessibilityProps['range'])
      : undefined
  const flags =
    (props.accessible === true
      ? Flag.element
      : props.accessible === false
        ? Flag.excluded
        : 0) |
    (props.accessibilityElementsHidden ||
    props.importantForAccessibility === 'no-hide-descendants'
      ? Flag.hidden
      : 0) |
    (state?.disabled ? Flag.disabled : 0) |
    (state?.selected ? Flag.selected : 0) |
    (state?.checked === true
      ? Flag.checked
      : state?.checked === 'mixed'
        ? Flag.mixed
        : state?.checked === false
          ? Flag.unchecked
          : 0) |
    (state?.expanded === true
      ? Flag.expanded
      : state?.expanded === false
        ? Flag.collapsed
        : 0) |
    (state?.busy ? Flag.busy : 0) |
    (props.accessibilityViewIsModal ? Flag.modal : 0) |
    (props.shouldGroupAccessibilityChildren ? Flag.group : 0) |
    (props.accessibilityIgnoresInvertColors ? Flag.ignoresInvertColors : 0) |
    (props.accessibilityShowsLargeContentViewer ? Flag.showsLargeContentViewer : 0) |
    (props.accessibilityRespondsToUserInteraction === false
      ? Flag.noUserInteraction
      : 0) |
    (!state?.disabled && (props.onAccessibilityTap || (props.accessible && props.onClick))
      ? Flag.activate
      : 0) |
    (props.onAccessibilityEscape ? Flag.escape : 0) |
    (props.onMagicTap ? Flag.magicTap : 0) |
    (props.onAccessibilityAction && role === Role.adjustable ? Flag.adjust : 0)
  return {
    flags,
    role,
    label: props.accessibilityLabel,
    hint: props.accessibilityHint,
    value: value?.text,
    range,
    identifier: props.testID,
    language: props.accessibilityLanguage,
    largeContentTitle: props.accessibilityLargeContentTitle,
    nativeID: props.nativeID,
    order: props.experimental_accessibilityOrder,
    actions: props.onAccessibilityAction ? props.accessibilityActions : undefined,
  }
}
export function accessibilityAction(
  props: NativeAccessibilityProps,
  index: number,
  instance?: PeachInstance | null,
) {
  const handler =
    index === AccessibilityAction.activate
      ? (props.onAccessibilityTap ?? props.onClick)
      : index === AccessibilityAction.escape
        ? props.onAccessibilityEscape
        : index === AccessibilityAction.magicTap
          ? props.onMagicTap
          : undefined
  if (handler) {
    const target = instance && tagForInstance(instance)
    if (target != null)
      handler({ target, currentTarget: target, nativeEvent: { target } })
    return
  }
  const name =
    index === AccessibilityAction.increment
      ? 'increment'
      : index === AccessibilityAction.decrement
        ? 'decrement'
        : props.accessibilityActions?.[index]?.name
  if (name) props.onAccessibilityAction?.({ nativeEvent: { actionName: name } })
}
