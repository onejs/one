import {
  createContext,
  use,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type KeyboardEvent,
  type PointerEvent as ReactPointerEvent,
  type ReactElement,
  type ReactNode,
} from 'react'
import { observeBounds } from '../platform/observedBounds'
import { SkinContext } from '../skin/context'
import { FieldContext, useFieldControl } from './fieldContext'
import {
  controlAttributes,
  hasCustomParts,
  hasSkinRole,
  RenderPart,
  renderPart,
  useMergedRefs,
  stateAttributes,
  type PartProps,
} from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useFormReset } from './primitives/formInput'
import {
  clamp,
  nearestThumb,
  percentOf,
  placeThumb,
  snapToStep,
  valueAtPointer,
} from './primitives/range'
import {
  toValues,
  type SliderOwnProps,
  type SliderState,
  type SliderValue,
  type SliderValueChangeReason,
} from './sliderTypes'
import { systemControls } from './systemControls'

// web: Base UI's parts. the Control takes presses and drags, the Track holds
// the Indicator and the Thumbs placed by percent, and each Thumb is the
// focusable `slider` that takes keys, named and described by its Field. hidden
// inputs carry the values into forms.

export type {
  SliderState,
  SliderValue,
  SliderValueChangeDetails,
  SliderValueChangeReason,
} from './sliderTypes'

export type SliderRootProps<Value extends SliderValue = number> = Omit<
  PartProps<SliderState>,
  keyof SliderOwnProps | 'onChange' | 'children'
> &
  SliderOwnProps<Value> & { children?: ReactNode }

type SliderContextValue = {
  native: boolean
  label: string | undefined
  labelledBy: string | undefined
  state: SliderState
  step: number
  largeStep: number
  format: Intl.NumberFormat
  rtl: boolean
  controlRef: (element: HTMLElement | null) => void
  trackRef: (element: HTMLElement | null) => void
  // what a pointer's place is read against: the Track, else the Control
  measured: () => HTMLElement | null
  move: (
    index: number,
    next: number,
    reason: SliderValueChangeReason,
    event?: Event,
  ) => readonly number[]
  commit: (
    reason: SliderValueChangeReason,
    event?: Event,
    values?: readonly number[],
  ) => void
  reset: () => void
  setDragging: (dragging: boolean) => void
}

const SliderContext = createContext<SliderContextValue | null>(null)

function useSlider(part: string) {
  const slider = use(SliderContext)
  if (!slider) throw new Error(`Slider.${part} must be inside Slider.Root`)
  return slider
}

function stateData(state: SliderState) {
  return stateAttributes({
    orientation: state.orientation,
    disabled: state.disabled,
    dragging: state.dragging,
  })
}

export function Root<Value extends SliderValue = number>(
  props: SliderRootProps<Value>,
): ReactElement
export function Root({
  value,
  defaultValue,
  onValueChange,
  onValueCommitted,
  min = 0,
  max = 100,
  step = 1,
  largeStep = 10,
  minStepsBetweenValues = 0,
  orientation = 'horizontal',
  disabled: disabledProp = false,
  name: nameProp,
  form,
  format: formatOptions,
  locale,
  children,
  'aria-label': ariaLabel,
  'aria-labelledby': ariaLabelledBy,
  ...props
}: SliderRootProps<SliderValue>) {
  const field = use(FieldContext)
  const skin = use(SkinContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const name = nameProp ?? field?.state.name
  const [inner, setInner] = useState(() => toValues(defaultValue) ?? [min])
  const controlledValues = useMemo(() => toValues(value), [value])
  const values = controlledValues ?? inner
  const range = Array.isArray(value ?? defaultValue)
  const native =
    !!systemControls.Slider &&
    !range &&
    orientation === 'horizontal' &&
    !onValueCommitted &&
    !props.render &&
    !hasSkinRole(children, skin, props.skin ?? 'slider') &&
    Number.isFinite(Math.fround(min)) &&
    Number.isFinite(Math.fround(max)) &&
    Math.fround(min) < Math.fround(max)
  const label = ariaLabel ?? field?.labelText
  const labelledBy = ariaLabelledBy ?? (ariaLabel == null ? field?.labelId : undefined)
  const fieldChange = field?.onChange
  const [dragging, setDragging] = useState(false)
  const control = useRef<HTMLElement>(null)
  const controlRef = useMergedRefs(control, observeBounds)
  const track = useRef<HTMLElement>(null)
  const trackRef = useMergedRefs(track, observeBounds)
  // a horizontal slider runs from the inline start, the right in right-to-left text
  const [rtl, setRtl] = useState(false)
  useLayoutEffect(() => {
    const element = control.current ?? track.current
    if (element) setRtl(getComputedStyle(element).direction === 'rtl')
  }, [orientation])
  const firstInput = useRef<HTMLInputElement>(null)

  const format = useMemo(
    () => new Intl.NumberFormat(locale, formatOptions),
    [locale, formatOptions],
  )
  const state = useMemo<SliderState>(
    () => ({ values, min, max, orientation, disabled, dragging }),
    [values, min, max, orientation, disabled, dragging],
  )
  const context = useMemo<SliderContextValue>(() => {
    const shape = (next: readonly number[]): SliderValue =>
      range ? next : (next[0] ?? min)
    // returns the values the slider holds after the change
    const set = (
      next: readonly number[],
      reason: SliderValueChangeReason,
      event?: Event,
    ) => {
      if (next.every((item, index) => item === values[index])) return values
      const details = changeDetails(reason, event)
      onValueChange?.(shape(next), details)
      if (details.canceled) return values
      setInner(next)
      fieldChange?.(shape(next))
      return next
    }
    return {
      native,
      label,
      labelledBy,
      state,
      step,
      largeStep,
      format,
      rtl: rtl && orientation === 'horizontal',
      controlRef,
      trackRef,
      measured: () => track.current ?? control.current,
      move: (index, next, reason, event) => {
        const snapped = snapToStep(clamp(next, min, max), min, step)
        return set(
          placeThumb(values, index, snapped, {
            min,
            max,
            gap: minStepsBetweenValues * step,
          }),
          reason,
          event,
        )
      },
      commit: (reason, event, committed = values) => {
        onValueCommitted?.(shape(committed), changeDetails(reason, event))
      },
      reset: () => set(toValues(defaultValue) ?? [min], 'form-reset'),
      setDragging,
    }
  }, [
    controlRef,
    trackRef,
    rtl,
    orientation,
    native,
    label,
    labelledBy,
    range,
    defaultValue,
    values,
    fieldChange,
    state,
    min,
    max,
    step,
    largeStep,
    minStepsBetweenValues,
    format,
    onValueChange,
    onValueCommitted,
  ])
  useFormReset(firstInput, context.reset)
  // a slider is no labelable element, so a press on the Label focuses a thumb
  useFieldControl(field, {
    id: undefined,
    name: nameProp,
    value: range ? values : values[0],
    required: false,
    disabled: disabledProp,
    labelable: false,
    input: () => null,
    focus: () => {
      const thumb = control.current?.querySelector<HTMLElement>('[role="slider"]')
      thumb?.focus()
      return thumb !== null && thumb !== undefined
    },
  })

  return (
    <SliderContext value={context}>
      {renderPart(
        'div',
        state,
        {
          ...stateData(state),
          role: 'group',
          'aria-label': ariaLabel,
          'aria-labelledby': ariaLabelledBy,
          'aria-disabled': disabled || undefined,
          children,
        },
        props,
        'slider',
      )}
      {values.map((item, index) => (
        <input
          // a value's position is its identity
          // oxlint-disable-next-line react/no-array-index-key
          key={index}
          ref={index === 0 ? firstInput : undefined}
          type="hidden"
          name={name}
          form={form}
          value={item}
          disabled={disabled}
        />
      ))}
    </SliderContext>
  )
}

// the area that takes presses: a press moves the nearest thumb there and a
// drag follows the pointer; a press on a thumb drags it without a jump
export function Control(props: PartProps<SliderState>): ReactElement {
  const slider = useSlider('Control')
  const { state } = slider
  // the values a drag has set so far, which the release commits
  const drag = useRef<{
    pointer: number
    index: number
    offset: number
    x: number
    y: number
    moved: boolean
    start: readonly number[]
    values: readonly number[]
  } | null>(null)
  // read against the Track, so the Control's padding is no part of the range
  const read = (element: HTMLElement, event: ReactPointerEvent<HTMLElement>) =>
    valueAtPointer(slider.measured() ?? element, event, {
      min: state.min,
      max: state.max,
      vertical: state.orientation === 'vertical',
      rtl: slider.rtl,
    })
  // the drag the press with this pointer started; another finger is ignored
  const dragOf = (event: ReactPointerEvent<HTMLElement>) =>
    drag.current?.pointer === event.pointerId ? drag.current : null
  const follow = (
    current: NonNullable<typeof drag.current>,
    event: ReactPointerEvent<HTMLElement>,
  ) => {
    const at = read(event.currentTarget, event)
    if (at === undefined) return
    current.x = event.clientX
    current.y = event.clientY
    current.moved = true
    current.values = slider.move(
      current.index,
      at + current.offset,
      'drag',
      event.nativeEvent,
    )
  }
  const NativeSlider = systemControls.Slider
  if (
    NativeSlider &&
    slider.native &&
    !slider.rtl &&
    !props.render &&
    !hasCustomParts(props.children, [Track, Indicator, Thumb])
  ) {
    return renderPart(
      'div',
      state,
      { ...controlAttributes, ...stateData(state), ref: slider.controlRef },
      {
        ...props,
        children: (
          <NativeSlider
            value={clamp(state.values[0] ?? state.min, state.min, state.max)}
            min={state.min}
            max={state.max}
            step={slider.step}
            disabled={state.disabled}
            label={slider.label}
            change={(next) => slider.move(0, next, 'drag')}
          />
        ),
      },
      'slider.control',
    )
  }
  return (
    <RenderPart
      name="slider.control"
      tag="div"
      state={state}
      own={{
        ...controlAttributes,
        ...stateData(state),
        ref: slider.controlRef,
        style: { touchAction: 'none' },
        onPointerDown: (event: ReactPointerEvent<HTMLElement>) => {
          if (state.disabled || event.button !== 0 || drag.current) return
          event.preventDefault()
          const control = event.currentTarget
          const at = read(control, event)
          if (at === undefined) return
          const pressed =
            event.target instanceof Element
              ? event.target.closest<HTMLElement>('[role="slider"]')
              : null
          const index = pressed
            ? Number(pressed.dataset.index ?? 0)
            : nearestThumb(state.values, at)
          const offset = pressed ? (state.values[index] ?? at) - at : 0
          const current = {
            pointer: event.pointerId,
            index,
            offset,
            x: event.clientX,
            y: event.clientY,
            moved: false,
            start: state.values,
            values: state.values,
          }
          drag.current = current
          control.setPointerCapture(event.pointerId)
          control
            .querySelector<HTMLElement>(`[role="slider"][data-index="${index}"]`)
            ?.focus({ preventScroll: true })
          slider.setDragging(true)
          if (!pressed)
            current.values = slider.move(index, at, 'track-press', event.nativeEvent)
        },
        onPointerMove: (event: ReactPointerEvent<HTMLElement>) => {
          const current = dragOf(event)
          if (current) follow(current, event)
        },
        onPointerUp: (event: ReactPointerEvent<HTMLElement>) => {
          const current = dragOf(event)
          if (!current) return
          // uikit folds the last movement into the lift
          if (event.clientX !== current.x || event.clientY !== current.y)
            follow(current, event)
          drag.current = null
          slider.setDragging(false)
          // a press that left every value where it was commits nothing
          if (current.values.every((item, at) => item === current.start[at])) return
          slider.commit(
            current.moved ? 'drag' : 'track-press',
            event.nativeEvent,
            current.values,
          )
        },
        onLostPointerCapture: (event: ReactPointerEvent<HTMLElement>) => {
          if (!dragOf(event)) return
          drag.current = null
          slider.setDragging(false)
        },
      }}
      props={props}
    />
  )
}

export function Track(props: PartProps<SliderState>): ReactElement {
  const { state, trackRef } = useSlider('Track')
  return renderPart(
    'div',
    state,
    { ...stateData(state), ref: trackRef, style: { position: 'relative' } },
    props,
    'slider.track',
  )
}

// the filled part of the track: from the start to one thumb, or between two
export function Indicator(props: PartProps<SliderState>): ReactElement {
  const { state } = useSlider('Indicator')
  const percents = state.values.map((item) => percentOf(item, state.min, state.max))
  const start = percents.length > 1 ? (percents[0] ?? 0) : 0
  const end = percents.at(-1) ?? 0
  const vertical = state.orientation === 'vertical'
  return renderPart(
    'div',
    state,
    {
      ...stateData(state),
      style: vertical
        ? { position: 'absolute', bottom: `${start}%`, height: `${end - start}%` }
        : {
            position: 'absolute',
            insetInlineStart: `${start}%`,
            width: `${end - start}%`,
          },
    },
    props,
    'slider.indicator',
  )
}

export type SliderThumbState = SliderState & { index: number; value: number }

export function Thumb({
  index = 0,
  ...props
}: PartProps<SliderThumbState> & { index?: number }): ReactElement {
  const slider = useSlider('Thumb')
  const field = use(FieldContext)
  const { state } = slider
  const value = state.values[index] ?? state.min
  const percent = percentOf(value, state.min, state.max)
  const vertical = state.orientation === 'vertical'
  return renderPart(
    'div',
    { ...state, index, value },
    {
      ...stateData(state),
      'data-index': String(index),
      role: 'slider',
      tabIndex: state.disabled ? -1 : 0,
      'aria-valuenow': value,
      'aria-valuemin': state.min,
      'aria-valuemax': state.max,
      'aria-valuetext': slider.format.format(value),
      'aria-orientation': state.orientation,
      'aria-disabled': state.disabled || undefined,
      'aria-label': slider.label,
      'aria-labelledby': props['aria-label'] == null ? slider.labelledBy : undefined,
      'aria-describedby': field?.messageIds,
      'aria-invalid': field?.state.valid === false || undefined,
      onFocus: () => field?.onFocus(),
      onBlur: () => field?.onBlur(),
      style: vertical
        ? { position: 'absolute', bottom: `${percent}%`, transform: 'translateY(50%)' }
        : {
            position: 'absolute',
            insetInlineStart: `${percent}%`,
            transform: `translateX(${slider.rtl ? 50 : -50}%)`,
          },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        // a chord is the platform's, and a key a child took is its own
        if (
          state.disabled ||
          event.defaultPrevented ||
          event.metaKey ||
          event.ctrlKey ||
          event.altKey
        )
          return
        const small = event.shiftKey ? slider.largeStep : slider.step
        // right to left, the right arrow moves toward the start
        const across = slider.rtl ? -small : small
        const next = {
          ArrowRight: value + across,
          ArrowUp: value + small,
          ArrowLeft: value - across,
          ArrowDown: value - small,
          PageUp: value + slider.largeStep,
          PageDown: value - slider.largeStep,
          Home: state.min,
          End: state.max,
        }[event.key]
        if (next === undefined) return
        event.preventDefault()
        const moved = slider.move(index, next, 'keyboard', event.nativeEvent)
        // a key at the end of the range, or one refused, commits nothing
        if (moved !== state.values) slider.commit('keyboard', event.nativeEvent, moved)
      },
    },
    props,
    'slider.thumb',
  )
}

// the formatted value, or each value of a range joined by an en dash
export function Value({
  children,
  ...props
}: Omit<PartProps<SliderState>, 'children'> & {
  children?: (formatted: string[], values: readonly number[]) => ReactNode
}): ReactElement {
  const slider = useSlider('Value')
  const { state } = slider
  const formatted = state.values.map((item) => slider.format.format(item))
  return renderPart(
    'output',
    state,
    {
      ...stateData(state),
      'aria-live': 'off',
      children: children ? children(formatted, state.values) : formatted.join(' – '),
    },
    props,
    'slider.value',
  )
}
