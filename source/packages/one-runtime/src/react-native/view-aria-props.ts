// react native's View (Libraries/Components/View/View.js) turns the aria-*,
// id and tabIndex aliases into the native accessibility props before they
// reach the host view. Pressable and the Touchables render a View, so every
// host they produce goes through the same mapping. props without any of these
// keys pass through unchanged.

export type AccessibilityState = {
  busy?: boolean
  checked?: boolean | 'mixed'
  disabled?: boolean
  expanded?: boolean
  selected?: boolean
}

type AccessibilityValue = {
  max?: number
  min?: number
  now?: number
  text?: string
}

export interface ViewAriaProps {
  [key: string]: unknown
  accessibilityState?: AccessibilityState | null
  accessibilityValue?: AccessibilityValue | null
  'aria-busy'?: boolean
  'aria-checked'?: boolean | 'mixed'
  'aria-disabled'?: boolean
  'aria-expanded'?: boolean
  'aria-hidden'?: boolean
  'aria-label'?: string
  'aria-labelledby'?: string
  'aria-live'?: 'polite' | 'assertive' | 'off'
  'aria-selected'?: boolean
  'aria-valuemax'?: number
  'aria-valuemin'?: number
  'aria-valuenow'?: number
  'aria-valuetext'?: string
  id?: string
  tabIndex?: 0 | -1
}

const MAPPED_KEYS = [
  'accessibilityState',
  'accessibilityValue',
  'aria-busy',
  'aria-checked',
  'aria-disabled',
  'aria-expanded',
  'aria-hidden',
  'aria-label',
  'aria-labelledby',
  'aria-live',
  'aria-selected',
  'aria-valuemax',
  'aria-valuemin',
  'aria-valuenow',
  'aria-valuetext',
  'id',
  'tabIndex',
] as const

export function hasDefinedKey(
  props: Record<string, unknown>,
  keys: readonly string[],
): boolean {
  for (const key of keys) if (props[key] !== undefined) return true
  return false
}

export function hasAriaState(props: ViewAriaProps): boolean {
  return (
    props['aria-busy'] != null ||
    props['aria-checked'] != null ||
    props['aria-disabled'] != null ||
    props['aria-expanded'] != null ||
    props['aria-selected'] != null
  )
}

// the accessibilityState every react native component builds from the aria
// state aliases, each alias taking precedence over the authored field
export function ariaAccessibilityState(
  props: ViewAriaProps,
  state: AccessibilityState | null | undefined,
): AccessibilityState {
  return {
    busy: props['aria-busy'] ?? state?.busy,
    checked: props['aria-checked'] ?? state?.checked,
    disabled: props['aria-disabled'] ?? state?.disabled,
    expanded: props['aria-expanded'] ?? state?.expanded,
    selected: props['aria-selected'] ?? state?.selected,
  }
}

export function resolveViewAriaProps(props: ViewAriaProps): Record<string, unknown> {
  if (!hasDefinedKey(props, MAPPED_KEYS)) return props
  const {
    accessibilityState: state,
    accessibilityValue: value,
    'aria-busy': _ariaBusy,
    'aria-checked': _ariaChecked,
    'aria-disabled': _ariaDisabled,
    'aria-expanded': _ariaExpanded,
    'aria-hidden': ariaHidden,
    'aria-label': ariaLabel,
    'aria-labelledby': ariaLabelledBy,
    'aria-live': ariaLive,
    'aria-selected': _ariaSelected,
    'aria-valuemax': ariaValueMax,
    'aria-valuemin': ariaValueMin,
    'aria-valuenow': ariaValueNow,
    'aria-valuetext': ariaValueText,
    id,
    tabIndex,
    ...rest
  } = props
  const processedProps: Record<string, unknown> = rest

  if (ariaLabelledBy !== undefined) {
    processedProps.accessibilityLabelledBy = ariaLabelledBy.split(/\s*,\s*/g)
  }
  if (ariaLabel !== undefined) processedProps.accessibilityLabel = ariaLabel
  if (ariaLive !== undefined) {
    processedProps.accessibilityLiveRegion = ariaLive === 'off' ? 'none' : ariaLive
  }
  if (ariaHidden !== undefined) {
    processedProps.accessibilityElementsHidden = ariaHidden
    if (ariaHidden === true) {
      processedProps.importantForAccessibility = 'no-hide-descendants'
    }
  }
  if (id !== undefined) processedProps.nativeID = id
  if (tabIndex !== undefined) processedProps.focusable = !tabIndex
  if (state != null || hasAriaState(props)) {
    processedProps.accessibilityState = ariaAccessibilityState(props, state)
  }
  if (
    value != null ||
    ariaValueMax != null ||
    ariaValueMin != null ||
    ariaValueNow != null ||
    ariaValueText != null
  ) {
    processedProps.accessibilityValue = {
      max: ariaValueMax ?? value?.max,
      min: ariaValueMin ?? value?.min,
      now: ariaValueNow ?? value?.now,
      text: ariaValueText ?? value?.text,
    }
  }
  return processedProps
}
