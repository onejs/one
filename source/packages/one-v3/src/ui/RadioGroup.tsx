import {
  createContext,
  use,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactElement,
} from 'react'
import { FieldContext, fieldControlProps, useFieldControl } from './fieldContext'
import { renderPart, stateAttributes, type PartProps } from './parts'
import { changeDetails } from './primitives/changeDetails'
import { useFormReset } from './primitives/formInput'
import {
  documentOrder,
  RovingContext,
  useRovingGroup,
  type RovingGroup,
} from './primitives/roving'
import type {
  RadioGroupOwnProps,
  RadioGroupState,
  RadioGroupValueChangeReason,
} from './radioTypes'

// Base UI's RadioGroup on the WAI-ARIA radio group pattern. the group is
// one tab stop, the checked radio or the first; the arrows on either axis move
// to the next radio and check it, and Space checks the focused one. each Radio
// keeps a hidden radio input, so the group submits its value, validates
// `required`, and a form reset restores the default.

export type {
  RadioGroupState,
  RadioGroupValueChangeDetails,
  RadioGroupValueChangeReason,
} from './radioTypes'

export type RadioGroupProps = Omit<
  PartProps<RadioGroupState>,
  keyof RadioGroupOwnProps | 'onChange'
> &
  RadioGroupOwnProps

type RadioEntry = { value: string; button: () => HTMLElement | null }

export type RadioGroupContextValue = {
  state: RadioGroupState
  name: string | undefined
  form: string | undefined
  // keyed by each radio's hidden input
  radios: Map<HTMLInputElement, RadioEntry>
  roving: RovingGroup
  select: (value: string, reason: RadioGroupValueChangeReason, event?: Event) => void
}

export const RadioGroupContext = createContext<RadioGroupContextValue | null>(null)

export function RadioGroup({
  value: valueProp,
  defaultValue,
  onValueChange,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name: nameProp,
  form,
  ...props
}: RadioGroupProps): ReactElement {
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const name = nameProp ?? field?.state.name
  const [inner, setInner] = useState(defaultValue)
  const value = valueProp ?? inner
  const roving = useRovingGroup({ orientation: 'both', loop: true, remember: false })
  const [radios] = useState(() => new Map<HTMLInputElement, RadioEntry>())
  const ordered = () => [...radios.keys()].sort(documentOrder)
  const firstInput = () => ordered()[0] ?? null
  // the radios register during commit, before this runs
  const resetInput = useRef<HTMLInputElement | null>(null)
  useLayoutEffect(() => {
    resetInput.current = firstInput()
  })

  const select = (next: string, reason: RadioGroupValueChangeReason, event?: Event) => {
    if (readOnly || next === value) return
    const details = changeDetails(reason, event)
    onValueChange?.(next, details)
    if (details.canceled) return
    setInner(next)
    field?.onChange(next)
  }
  useFieldControl(field, {
    id: props.id,
    name: nameProp,
    value,
    required,
    disabled: disabledProp,
    labelable: false,
    input: firstInput,
    focus: () => {
      const inputs = ordered()
      const input =
        inputs.find((element) => radios.get(element)?.value === value) ?? inputs[0]
      const target = input && radios.get(input)?.button()
      target?.focus()
      return Boolean(target)
    },
  })
  useFormReset(resetInput, () => {
    if (defaultValue !== undefined) select(defaultValue, 'form-reset')
    else if (value !== undefined) {
      setInner(undefined)
      field?.onChange(undefined)
    }
  })

  const state = useMemo<RadioGroupState>(
    () => ({ value, disabled, readOnly, required }),
    [value, disabled, readOnly, required],
  )
  const latestSelect = useRef(select)
  useLayoutEffect(() => {
    latestSelect.current = select
  })
  const context = useMemo<RadioGroupContextValue>(
    () => ({
      state,
      name,
      form,
      radios,
      roving,
      select: (next, reason, event) => latestSelect.current(next, reason, event),
    }),
    [state, name, form, radios, roving],
  )
  return (
    <RadioGroupContext value={context}>
      <RovingContext value={roving}>
        {renderPart(
          'div',
          state,
          {
            ...stateAttributes({ disabled, readonly: readOnly, required }),
            ...fieldControlProps(field, props.id),
            role: 'radiogroup',
            'aria-required': required || undefined,
            'aria-disabled': disabled || undefined,
            'aria-readonly': readOnly || undefined,
            onKeyDown: (event) => {
              const moved = roving.onKeyDown(event)
              const entry =
                moved && [...radios.values()].find((radio) => radio.button() === moved)
              if (entry) select(entry.value, 'keyboard', event.nativeEvent)
            },
            onBlur: (event) => {
              roving.onBlur(event)
              if (!event.currentTarget.contains(event.relatedTarget)) field?.onBlur()
            },
            onFocus: () => field?.onFocus(),
          },
          props,
          'radio-group',
        )}
      </RovingContext>
    </RadioGroupContext>
  )
}
