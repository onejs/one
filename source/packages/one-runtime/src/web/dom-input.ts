import { styleField } from '../core/style/schema'
import { controlColors, domControlTint, domTextColor } from '../core/web/dom-color'
import {
  dateComponents,
  formatDateInput,
  parseDateInput,
  type DateInputType,
} from '../core/web/dom-input-date'
import { domControlName } from '../core/web/dom-name'
import { pseudoStates } from '../core/web/pcssContract'
import { readStyleFields } from './client'
import { batchDOMStates, domDisabled, setDOMState } from './dom-state'
import {
  readDOMText,
  TextCommand,
  TextFlag,
  writeDOMSelection,
  writeDOMText,
} from './dom-text'
import type { DOMInputEvents, PeachCore } from './coreContract'
import type { PeachInstance } from './react-client'

const PLACEHOLDER_SHOWN = 1 << pseudoStates.indexOf('placeholder-shown')
const CHECKED = 1 << pseudoStates.indexOf('checked')
const APPEARANCE = styleField('appearance')
const APPEARANCE_NONE = 1
const FONT_SIZE = styleField('fontSize')
const LINE_HEIGHT = styleField('lineHeight')
const INPUT_STYLES = new Set([...controlColors, APPEARANCE, FONT_SIZE, LINE_HEIGHT])

const textInputTypes = [
  'text',
  'password',
  'email',
  'tel',
  'url',
  'search',
  'number',
] as const
type TextInputType = (typeof textInputTypes)[number]
// the element paints these itself, with no native control on any platform
const paintedInputTypes = [
  'hidden',
  'submit',
  'reset',
  'button',
  'image',
  'file',
] as const
type PaintedInputType = (typeof paintedInputTypes)[number]
export type InputType =
  | TextInputType
  | DateInputType
  | PaintedInputType
  | 'checkbox'
  | 'radio'
  | 'range'
  | 'color'
type DOMInputIdentity = {
  id: string
  label: string
  hint?: string
  disabled: boolean
  tint?: number
  acknowledged: number
  revision: number
}
export type DOMTextInputSpec = DOMInputIdentity & {
  kind: 'text' | 'password' | 'textarea'
  type: TextInputType
  value: string
  placeholder: string
  cssPlaceholder?: boolean
  focus: { value: boolean; acknowledged: number; revision: number }
  selection: InputSelection & { revision: number }
  fontSize: number
  lineHeight?: number
  textColor?: number
  cssTextStyle: boolean
  inputMode: string
  enterKeyHint: string
  autoComplete: string
  keyboardDismissOffset?: number
  autoCapitalize?: string
  autoCorrect?: boolean
  spellCheck?: boolean
  maxLength?: number
  readOnly: boolean
  rows?: number
}

type DOMNonTextInput =
  | { kind: 'checkbox'; value: boolean; isSwitch?: boolean }
  | { kind: 'radio'; value: boolean }
  | { kind: 'color'; value: string }
  | {
      kind: 'date'
      value: number
      min?: number
      max?: number
      components: (typeof dateComponents)[DateInputType]
    }
  | {
      kind: 'range'
      value: number
      min: number
      max: number
      step: number
      valueText?: string
      hidesTrack: boolean
      hidesThumb: boolean
    }

export type DOMInputSpec = DOMTextInputSpec | (DOMInputIdentity & DOMNonTextInput)

type InputSelection = { start: number; end: number }

type InputState = {
  type: InputType
  value: string | number | boolean
  acknowledged: number
  revision: number
  focusAcknowledged: number
  focusRevision: number
  selectionRevision: number
  spec?: string
  initialDate?: number
  placeholderShown?: boolean
  checkedShown?: boolean
}

// visually-hidden form-proxy inputs (aria-hidden, negative tabIndex, non-interactive)
// keep DOM form participation without spawning a native UIHostingController or UITextField
export function isHiddenFormProxyInput(props: Record<string, unknown>): boolean {
  const ariaHidden = props['aria-hidden']
  if (ariaHidden !== true && ariaHidden !== 'true') return false
  const tabIndex = props.tabIndex
  if (tabIndex === undefined || !(Number(tabIndex) < 0)) return false
  const style = props.style
  if (!style || typeof style !== 'object' || Array.isArray(style)) return false
  const pointerEvents = 'pointerEvents' in style ? style.pointerEvents : undefined
  const opacity = 'opacity' in style ? style.opacity : undefined
  return pointerEvents === 'none' || opacity === 0
}

const inputs = new WeakMap<PeachInstance, InputState>()

export function inputType(type: string | undefined): InputType {
  const name = type?.toLowerCase()
  if (name === 'checkbox' || name === 'radio' || name === 'range' || name === 'hidden')
    return name
  switch (name) {
    case 'password':
    case 'email':
    case 'tel':
    case 'url':
    case 'search':
    case 'number':
    case 'date':
    case 'time':
    case 'datetime-local':
    case 'color':
    case 'submit':
    case 'reset':
    case 'button':
    case 'image':
    case 'file':
      return name
    default:
      return 'text'
  }
}

export function isDateInput(type: InputType): type is DateInputType {
  return type === 'date' || type === 'time' || type === 'datetime-local'
}

export function isCheckable(type: InputType): type is 'checkbox' | 'radio' {
  return type === 'checkbox' || type === 'radio'
}

export function isTextInput(type: InputType): type is TextInputType {
  return textInputTypes.some((candidate) => candidate === type)
}

function isPaintedInput(type: InputType): type is PaintedInputType {
  return paintedInputTypes.some((candidate) => candidate === type)
}

export function hasNativeDOMInput(core: PeachCore, type: InputType) {
  return (
    !!core.configureInput &&
    !isPaintedInput(type) &&
    // a host without supportsInput has no radio button
    (core.supportsInput?.(type) ?? type !== 'radio')
  )
}

function colorInput(value: unknown) {
  return typeof value === 'string' && /^#[0-9a-f]{6}$/i.test(value)
    ? value.toLowerCase()
    : '#000000'
}

export function domInputDefaultValue({ dom }: PeachInstance) {
  const props = dom?.props
  const text =
    dom?.tag === 'textarea' && typeof props?.children === 'string' ? props.children : ''
  return String(props?.defaultValue ?? props?.value ?? text)
}

export function domInputLength(length: unknown) {
  const value = Number(length)
  return value >= 0 && value <= 0x7fffffff ? Math.trunc(value) : -1
}

export function domInputValue(instance: PeachInstance) {
  const props = instance.dom?.props
  const state = inputs.get(instance)
  if (isCheckable(inputType(props?.type))) return String(props?.value ?? 'on')
  const field = readDOMText(instance)
  if (field) return field.value
  return String(state?.value ?? props?.value ?? props?.defaultValue ?? '')
}

export function domInputChecked(instance: PeachInstance) {
  const props = instance.dom?.props
  const state = inputs.get(instance)
  return state?.type === inputType(props?.type)
    ? state.value === true
    : !!(props?.checked ?? props?.defaultChecked)
}

// :checked follows checkedness, which the attribute only seeds
function showChecked(instance: PeachInstance) {
  const state = inputs.get(instance)
  const { container } = instance
  if (!state || !isCheckable(state.type) || !container.nativeCSS) return
  const checked = state.value === true
  if (state.checkedShown === checked) return
  state.checkedShown = checked
  setDOMState(container, instance.node, CHECKED, checked)
}

// whether a commit has seeded this checkbox or radio's checkedness
export function domCheckedSeeded(instance: PeachInstance) {
  return inputs.get(instance)?.type === inputType(instance.dom?.props.type)
}

function inputState(
  instance: PeachInstance,
  type: InputType,
  value: InputState['value'],
  previous?: InputState,
): InputState {
  if (previous && isTextInput(previous.type) && !isTextInput(type))
    writeDOMText(instance, TextCommand.clear)
  return {
    type,
    value,
    acknowledged: 0,
    revision: (previous?.revision ?? -1) + 1,
    focusAcknowledged: 0,
    focusRevision: (previous?.focusRevision ?? -1) + 1,
    selectionRevision: 0,
  }
}

function setInputValue(
  instance: PeachInstance,
  type: InputType,
  value: string | boolean,
  previous?: InputState,
) {
  if (previous?.type === type) previous.value = value
  else {
    if (
      previous?.spec !== undefined &&
      !(isTextInput(previous.type) && isTextInput(type))
    )
      instance.container.core.clearDOMControl?.(instance.node)
    inputs.set(instance, inputState(instance, type, value, previous))
  }
}

// a checkbox or radio's checkedness after a commit or an event: a controlled
// `checked` wins, else the default seeds it once. true when it became checked
export function commitDOMChecked(instance: PeachInstance) {
  const props = instance.dom?.props
  const type = inputType(props?.type)
  if (!props || !isCheckable(type)) return false
  const previous = inputs.get(instance)
  const kept = previous?.type === type
  const was = kept && previous.value === true
  const checked = !!(props.checked ?? (kept ? was : props.defaultChecked))
  setInputValue(instance, type, checked, previous)
  showChecked(instance)
  return checked && !was
}

// a script's write to value or checked: the field shows it and no event fires
export function writeDOMInput(
  instance: PeachInstance,
  value: string | boolean,
  configure: () => void,
) {
  const props = instance.dom?.props
  if (!props) return
  const type = inputType(props.type)
  setInputValue(instance, type, value, inputs.get(instance))
  if (
    typeof value === 'string' &&
    isTextInput(type) &&
    writeDOMText(instance, TextCommand.value, value)
  )
    inputs.get(instance)!.selectionRevision++
  showChecked(instance)
  configure()
}

export function domInputSelection(instance: PeachInstance) {
  return readDOMText(instance)?.selection
}

export function reviseDOMInputSelection(
  instance: PeachInstance,
  start: number,
  end: number,
  direction?: string,
) {
  if (!writeDOMSelection(instance, start, end, direction)) return false
  markDOMInputSelection(instance)
  return true
}

export function markDOMInputSelection(instance: PeachInstance) {
  const state = inputs.get(instance)
  if (state) state.selectionRevision++
}

export function lastDOMInputSpec(instance: PeachInstance) {
  return inputs.get(instance)?.spec
}

export function releaseDOMInput(instance: PeachInstance) {
  if (inputs.delete(instance)) instance.container.core.clearDOMControl?.(instance.node)
}

function finite(value: unknown, fallback: number) {
  if ((typeof value !== 'string' || !value.trim()) && typeof value !== 'number')
    return fallback
  const number = Number(value)
  return Number.isFinite(number) ? number : fallback
}

export function reviseDOMInputFocus(instance: PeachInstance) {
  const state = inputs.get(instance)
  if (!state || !isTextInput(state.type)) return false
  state.focusAcknowledged = 0
  state.focusRevision++
  return true
}

// `write` settles what its inputs hold and names each one to configure: a control is
// configured from the style its state gives it, so every state reaches the core first
export function commitDOMInputs(
  container: PeachInstance['container'],
  configure: (input: PeachInstance) => void,
  write: (configure: (input: PeachInstance) => void) => void,
) {
  const inputs = new Set<PeachInstance>()
  batchDOMStates(container, () => write((input) => inputs.add(input)))
  batchDOMStates(container, () => {
    for (const input of inputs) configure(input)
  })
}

export function commitDOMInput(
  instance: PeachInstance,
  dispatchChange: () => void,
  dispatchFocusChange: (focused: boolean) => void,
  dispatchSelection: () => void,
  submit: () => void,
  paste: (items: unknown[]) => boolean,
) {
  const core = instance.container.core
  const dom = instance.dom
  if (!dom) return
  const { props } = dom
  const multiline = dom.tag === 'textarea'
  const type = multiline ? 'text' : inputType(props.type)
  const previous = inputs.get(instance)
  if (isPaintedInput(type)) {
    if (previous && previous.type !== type)
      setInputValue(instance, type, String(props.value ?? previous.value), previous)
    return
  }
  const state =
    previous?.type === type
      ? previous
      : inputState(instance, type, domInputDefaultValue(instance), previous)
  const disabled = domDisabled(instance)
  const maxLength = domInputLength(props.maxLength)
  let field: ReturnType<typeof readDOMText>
  if (isTextInput(type)) {
    const flags =
      (type !== 'email' && type !== 'number' ? TextFlag.selectable : 0) |
      (multiline ? TextFlag.multiline : 0) |
      (props.readOnly ? TextFlag.readOnly : 0) |
      (disabled ? TextFlag.disabled : 0)
    // another type can give the field another text as it is configured
    const retyped = previous && previous !== state ? readDOMText(instance) : undefined
    const configured = writeDOMText(
      instance,
      TextCommand.configure,
      String(props.value ?? state.value),
      flags,
      maxLength,
      0,
      multiline ? instance.textareaRows : 0,
    )
    const value = props.value === undefined ? configured?.value : String(props.value)
    field =
      value === configured?.value
        ? configured
        : writeDOMText(instance, TextCommand.value, value)
    if (field) {
      const before = retyped ?? configured
      if (before && field.value !== before.value) state.selectionRevision++
      state.value = field.value
    }
  }
  const hasControl =
    !isHiddenFormProxyInput(props) &&
    ((multiline && !!core.configureTextarea) || hasNativeDOMInput(core, type))
  const computed = hasControl && core.computedStyle?.(instance.node)
  const entries = computed ? readStyleFields(computed, INPUT_STYLES) : undefined
  const appearance = entries?.find(({ field }) => field === APPEARANCE)?.value
  // the page draws its own checkbox or radio
  const unstyled = appearance?.[0] === APPEARANCE_NONE
  const nativeInput = hasControl && !(isCheckable(type) && unstyled)
  const common = {
    id: props['data-testid'] ?? props.id ?? '',
    ...domControlName(instance, nativeInput),
    disabled,
    tint: domControlTint(entries),
    acknowledged: state.acknowledged,
    revision: state.revision,
  }
  let spec: DOMInputSpec
  if (isCheckable(type)) {
    const role =
      typeof props.role === 'string'
        ? props.role.trim().toLowerCase().split(/\s+/)[0]
        : undefined
    spec = {
      ...common,
      kind: type,
      ...(type === 'checkbox' && role === 'switch' ? { isSwitch: true } : undefined),
      // checkedness, which commitDOMChecked reconciles with a controlled `checked`
      // only once a click's listeners have run
      value:
        previous?.type === type
          ? state.value === true
          : !!(props.checked ?? props.defaultChecked),
    }
  } else if (type === 'range') {
    const min = finite(props.min, 0)
    const max = Math.max(finite(props.max, 100), min)
    const value = finite(props.value ?? state.value, min / 2 + max / 2)
    const step = finite(props.step, 1)
    spec = {
      ...common,
      disabled: common.disabled || max === min,
      kind: 'range',
      min,
      max: max === min ? min + 1 : max,
      step: props.step === 'any' ? 0 : step > 0 ? step : 1,
      value: Math.max(min, Math.min(value, max)),
      valueText: props['aria-valuetext'],
      hidesTrack: unstyled,
      // the core answers none where the page draws the ::-webkit-slider-thumb
      hidesThumb: appearance?.[1] === APPEARANCE_NONE,
    }
  } else if (isDateInput(type)) {
    const min = parseDateInput(type, props.min)
    const max = parseDateInput(type, props.max)
    const validRange = min === undefined || max === undefined || min <= max
    const rawValue = props.value ?? state.value
    const stamp = parseDateInput(type, rawValue)
    state.initialDate ??=
      parseDateInput(type, formatDateInput(type, Date.now())) ?? Date.now()
    const picked = stamp ?? state.initialDate
    state.value = stamp === undefined ? '' : String(rawValue)
    spec = {
      ...common,
      disabled: common.disabled || !!props.readOnly || !validRange,
      kind: 'date',
      value: validRange
        ? Math.max(min ?? -Infinity, Math.min(max ?? Infinity, picked))
        : picked,
      min: validRange ? min : undefined,
      max: validRange ? max : undefined,
      components: dateComponents[type],
    }
  } else if (type === 'color') {
    spec = { ...common, kind: 'color', value: colorInput(props.value ?? state.value) }
  } else {
    const offset = Number(props['data-one-keyboard-dismiss-offset'])
    spec = {
      ...common,
      kind: multiline ? 'textarea' : type === 'password' ? 'password' : 'text',
      type,
      value: String(state.value),
      placeholder: props.placeholder ?? '',
      cssPlaceholder: !multiline && !!instance.container.nativeCSS,
      cssTextStyle: !!instance.container.nativeCSS,
      focus: {
        value: core.focused?.(instance.container.surface).node === instance.node,
        acknowledged: state.focusAcknowledged,
        revision: state.focusRevision,
      },
      selection: {
        start: 0,
        end: 0,
        ...field?.range,
        revision: state.selectionRevision,
      },
      readOnly: !!props.readOnly,
      rows: multiline ? instance.textareaRows : undefined,
      fontSize: entries?.find(({ field }) => field === FONT_SIZE)?.value[0] || 16,
      lineHeight: multiline
        ? entries?.find(({ field }) => field === LINE_HEIGHT)?.value[0]
        : undefined,
      textColor: domTextColor(entries),
      inputMode: instance.inputMode,
      enterKeyHint: instance.enterKeyHint,
      autoComplete: instance.autocomplete,
      keyboardDismissOffset: Number.isFinite(offset) && offset > 0 ? offset : undefined,
      autoCapitalize: props.autoCapitalize,
      autoCorrect:
        props.autoCorrect === undefined ? undefined : props.autoCorrect !== 'off',
      spellCheck:
        props.spellCheck === undefined
          ? undefined
          : props.spellCheck !== false && props.spellCheck !== 'false',
      maxLength: maxLength < 0 ? undefined : maxLength,
    }
  }
  if (spec.kind !== 'date') state.value = spec.value
  inputs.set(instance, state)
  // the live value, typed natively into an uncontrolled field, is only known here
  const placeholderShown =
    (spec.kind === 'text' || spec.kind === 'password' || spec.kind === 'textarea') &&
    props.placeholder !== undefined &&
    spec.value === ''
  if (instance.container.nativeCSS && placeholderShown !== state.placeholderShown) {
    state.placeholderShown = placeholderShown
    setDOMState(instance.container, instance.node, PLACEHOLDER_SHOWN, placeholderShown)
  }
  if (!nativeInput) {
    if (previous?.spec !== undefined) {
      core.clearDOMControl?.(instance.node)
      if (previous === state)
        inputs.set(instance, {
          ...state,
          ...inputState(instance, type, state.value, state),
          spec: undefined,
        })
    }
    return
  }
  const serialized = JSON.stringify(spec)
  if (state.spec === serialized) return
  state.spec = serialized
  const reconcile = () => {
    if (inputs.get(instance) === state)
      commitDOMInput(
        instance,
        dispatchChange,
        dispatchFocusChange,
        dispatchSelection,
        submit,
        paste,
      )
  }
  const handlers: DOMInputEvents = [
    (value, count, revision) => {
      if (
        inputs.get(instance) !== state ||
        revision !== state.revision ||
        count <= state.acknowledged
      )
        return
      state.acknowledged = count
      const next =
        isDateInput(type) && typeof value === 'number'
          ? formatDateInput(type, value)
          : type === 'color'
            ? colorInput(value)
            : value
      if (
        !domDisabled(instance) &&
        typeof next === typeof state.value &&
        next !== state.value
      ) {
        // a checkbox flips in the click its change dispatches
        if (type !== 'checkbox') state.value = next
        if (typeof next === 'string' && isTextInput(type))
          writeDOMText(instance, TextCommand.value, next)
        showChecked(instance)
        dispatchChange()
      }
      reconcile()
    },
    (focused, count, revision) => {
      if (
        inputs.get(instance) !== state ||
        revision !== state.focusRevision ||
        count <= state.focusAcknowledged
      )
        return
      state.focusAcknowledged = count
      dispatchFocusChange(focused)
      reconcile()
    },
    (start, end, revision) => {
      if (inputs.get(instance) !== state || state.selectionRevision !== revision) return
      const current = domInputSelection(instance)
      if (!current || (current.start === start && current.end === end)) return
      writeDOMSelection(instance, start, end)
      dispatchSelection()
    },
    submit,
    (items) => inputs.get(instance) === state && !domDisabled(instance) && paste(items),
  ]
  if (multiline && 'focus' in spec && core.configureTextarea)
    core.configureTextarea(instance.node, spec, ...handlers)
  else core.configureInput?.(instance.node, spec, serialized, ...handlers)
}
