import { NativeSystemSlider } from '@one/runtime/ios/native-swift-ui'
import {
  Children,
  createContext,
  isValidElement,
  use,
  useMemo,
  useState,
  type ReactElement,
  type ReactNode,
} from 'react'
import { useControlled } from '../platform/controlled'
import { SkinContext } from '../skin/context'
import { FieldContext, useFieldControl } from './fieldContext'
import {
  controlAttributes,
  hasCustomParts,
  hasSkinRole,
  renderPart,
  stateAttributes,
  type PartProps,
} from './parts'
import { changeDetails } from './primitives/changeDetails'
import * as Parts from './Slider.tsx'
import {
  toValues,
  type SliderState,
  type SliderValue,
  type SliderValueChangeDetails,
} from './sliderTypes'

export type {
  SliderState,
  SliderValue,
  SliderValueChangeDetails,
  SliderValueChangeReason,
} from './sliderTypes'

export type { SliderRootProps, SliderThumbState } from './Slider.tsx'
type SliderRootProps<Value extends SliderValue = number> = Parts.SliderRootProps<Value>
type SliderThumbState = Parts.SliderThumbState

type SliderContextValue = {
  state: SliderState
  value: number
  step: number
  label: string | undefined
  hint: string | undefined
  format: Intl.NumberFormat
  change: (next: number) => void
}

const SliderContext = createContext<SliderContextValue | null>(null)

export function Root<Value extends SliderValue = number>(
  props: SliderRootProps<Value>,
): ReactElement
export function Root(props: SliderRootProps<SliderValue>) {
  const skin = use(SkinContext)
  const [inner, setInner] = useState(() => props.defaultValue ?? props.min ?? 0)
  const value = props.value ?? inner
  const change = (next: SliderValue, details: SliderValueChangeDetails) => {
    props.onValueChange?.(next, details)
    if (!details.canceled) setInner(next)
  }
  if (
    Array.isArray(value) ||
    props.orientation === 'vertical' ||
    hasSkinRole(props.children, skin, props.skin ?? 'slider') ||
    drawsParts(props.children)
  )
    return <Parts.Root {...props} value={value} onValueChange={change} />
  return <SystemRoot {...props} value={value} onValueChange={change} />
}

// true when the app styles or replaces what the system draws inside a Control
function drawsParts(node: ReactNode): boolean {
  return Children.toArray(node).some(
    (child) =>
      isValidElement<PartProps<SliderState>>(child) &&
      (child.type === Control
        ? hasCustomParts(child.props.children, [Track, Indicator, Thumb])
        : drawsParts(child.props.children)),
  )
}

// the system slider takes a single value and reports changes during a drag.
function SystemRoot({
  value,
  defaultValue,
  onValueChange,
  min = 0,
  max = 100,
  step = 1,
  disabled: disabledProp = false,
  name,
  format: formatOptions,
  locale,
  children,
  // web only: the system slider has no large step, gap, orientation or form
  onValueCommitted: _committed,
  largeStep: _largeStep,
  minStepsBetweenValues: _gap,
  orientation: _orientation,
  form: _form,
  // names the system slider
  'aria-label': ariaLabel,
  ...props
}: SliderRootProps<SliderValue>) {
  if (Array.isArray(value ?? defaultValue)) {
    throw new Error('Slider ranges have no iOS system slider yet')
  }
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const current = toValues(value)?.[0] ?? min
  // the system slider takes no focus, so a press on the Label does nothing
  useFieldControl(field, {
    id: undefined,
    name,
    value: current,
    required: false,
    disabled: disabledProp,
    labelable: true,
    input: () => null,
    focus: () => false,
  })
  const fieldChange = field?.onChange
  const hint = field?.messageText
  const format = useMemo(
    () => new Intl.NumberFormat(locale, formatOptions),
    [locale, formatOptions],
  )
  const label = ariaLabel ?? field?.labelText
  const context = useMemo<SliderContextValue>(
    () => ({
      state: {
        values: [current],
        min,
        max,
        orientation: 'horizontal',
        disabled,
        dragging: false,
      },
      value: current,
      step,
      label,
      hint,
      format,
      change: (next) => {
        if (next === current) return
        const details = changeDetails<'drag'>('drag')
        onValueChange?.(next, details)
        if (details.canceled) return
        fieldChange?.(next)
      },
    }),
    [current, min, max, step, disabled, label, hint, format, onValueChange, fieldChange],
  )
  return (
    <SliderContext value={context}>
      {renderPart(
        'div',
        context.state,
        { ...stateData(context.state), role: 'group', children },
        props,
      )}
    </SliderContext>
  )
}

// the Track, Indicator and Thumb an app writes inside are drawn by the system
export function Control(props: PartProps<SliderState>) {
  const slider = use(SliderContext)
  if (!slider) return <Parts.Control {...props} />
  const { children: _children, ...partProps } = props
  const { state } = slider
  return renderPart(
    'div',
    state,
    {
      ...controlAttributes,
      ...stateData(state),
      children: <SystemSlider slider={slider} />,
    },
    partProps,
  )
}

type SliderChange = { value: number; eventCount: number; revision: number }

function SystemSlider({ slider }: { slider: SliderContextValue }) {
  const { min, max, disabled } = slider.state
  const { value, step, label, hint, change } = slider
  const controlled = useControlled<SliderChange>((event) => change(event.value))
  if (![value, min, max, step].every(Number.isFinite))
    throw new Error('Slider value, in bounds, and step must be finite numbers')
  if (min >= max)
    throw new Error('Slider in lower bound must be less than the upper bound')
  if (step <= 0) throw new Error('Slider step must be greater than 0')
  if (value < min || value > max)
    throw new Error('Slider value must be within its in bounds')
  return (
    <NativeSystemSlider
      value={value}
      minimum={min}
      maximum={max}
      step={step}
      ticks
      label={label ?? ''}
      hint={hint ?? ''}
      disabled={disabled}
      acknowledgedEvent={controlled.acknowledgedEvent}
      revision={controlled.revision}
      onSystemSliderChange={({ nativeEvent }: { nativeEvent: SliderChange }) =>
        controlled.onNativeChange(nativeEvent)
      }
    />
  )
}

export function Track(props: PartProps<SliderState>) {
  return use(SliderContext) ? null : <Parts.Track {...props} />
}

export function Indicator(props: PartProps<SliderState>) {
  return use(SliderContext) ? null : <Parts.Indicator {...props} />
}

export function Thumb(props: PartProps<SliderThumbState> & { index?: number }) {
  return use(SliderContext) ? null : <Parts.Thumb {...props} />
}

export function Value(
  props: Omit<PartProps<SliderState>, 'children'> & {
    children?: (formatted: string[], values: readonly number[]) => ReactNode
  },
) {
  const slider = use(SliderContext)
  if (!slider) return <Parts.Value {...props} />
  const { children, ...partProps } = props
  const { state } = slider
  const formatted = [slider.format.format(slider.value)]
  return renderPart(
    'output',
    state,
    {
      ...stateData(state),
      'aria-live': 'off',
      children: children ? children(formatted, state.values) : formatted[0],
    },
    partProps,
  )
}

function stateData(state: SliderState) {
  return stateAttributes({
    orientation: state.orientation,
    disabled: state.disabled,
    dragging: state.dragging,
  })
}
