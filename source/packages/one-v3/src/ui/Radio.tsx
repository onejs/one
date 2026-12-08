import {
  createContext,
  use,
  useCallback,
  useMemo,
  useRef,
  type ReactElement,
} from 'react'
import { renderPart, stateAttributes, useMergedRefs, type PartProps } from './parts'
import { VISUALLY_HIDDEN } from './primitives/formInput'
import { useRovingItem } from './primitives/roving'
import { RadioGroupContext } from './RadioGroup'
import type { RadioIndicatorOwnProps, RadioOwnProps, RadioState } from './radioTypes'

// a button with the radio role inside a RadioGroup, as Base UI draws it,
// so the Indicator is a styleable part; a hidden radio input carries the
// group's value into forms. Enter does nothing, as on a native radio.

export type { RadioState } from './radioTypes'

export type RadioRootProps = Omit<PartProps<RadioState>, keyof RadioOwnProps> &
  RadioOwnProps
export type RadioIndicatorProps = PartProps<RadioState> & RadioIndicatorOwnProps

const RadioContext = createContext<{
  state: RadioState
  attributes: Record<`data-${string}`, string>
} | null>(null)

export function Root({
  value,
  disabled: disabledProp = false,
  ...props
}: RadioRootProps): ReactElement {
  const group = use(RadioGroupContext)
  if (!group) throw new Error('Radio.Root must be inside RadioGroup')
  const { state: groupState, radios, roving } = group
  const checked = groupState.value === value
  const disabled = disabledProp || groupState.disabled
  const item = useRovingItem(roving, { focusable: !disabled, preferred: checked })
  const button = useRef<HTMLElement | null>(null)
  const ref = useMergedRefs(button, item.ref)
  const registerInput = useCallback(
    (node: HTMLInputElement | null) => {
      if (!node) return
      radios.set(node, { value, button: () => button.current })
      return () => {
        radios.delete(node)
      }
    },
    [radios, value],
  )
  const { readOnly, required } = groupState
  const context = useMemo(
    () => ({
      state: { checked, disabled, readOnly, required },
      attributes: stateAttributes({
        checked,
        unchecked: !checked,
        disabled,
        readonly: readOnly,
        required,
      }),
    }),
    [checked, disabled, readOnly, required],
  )
  const { state, attributes } = context
  return (
    <RadioContext value={context}>
      {renderPart(
        'button',
        state,
        {
          ...attributes,
          ref,
          type: 'button',
          role: 'radio',
          'aria-checked': checked,
          disabled,
          tabIndex: item.tabIndex,
          onFocus: item.onFocus,
          onKeyDown: (event) => {
            if (event.key === 'Enter') event.preventDefault()
          },
          onClick: (event) => group.select(value, 'press', event.nativeEvent),
        },
        props,
        'radio',
      )}
      <input
        // registers during commit, so the group finds its radios at mount
        ref={registerInput}
        type="radio"
        aria-hidden
        tabIndex={-1}
        name={group.name}
        value={value}
        form={group.form}
        checked={checked}
        // unnamed inputs do not group, so required holds only while none is checked
        required={groupState.required && groupState.value === undefined}
        disabled={disabled}
        style={VISUALLY_HIDDEN}
        // validation focuses the input; the radio takes it
        onFocus={() => button.current?.focus()}
        onChange={() => undefined}
      />
    </RadioContext>
  )
}

// shown while checked
export function Indicator({
  keepMounted = false,
  ...props
}: RadioIndicatorProps): ReactElement | null {
  const context = use(RadioContext)
  if (!context) throw new Error('Radio.Indicator must be inside Radio.Root')
  if (!context.state.checked && !keepMounted) return null
  return renderPart(
    'span',
    context.state,
    { ...context.attributes, 'aria-hidden': true },
    props,
    'radio.indicator',
  )
}
