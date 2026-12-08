import {
  cloneElement,
  createContext,
  use,
  useMemo,
  useState,
  type ReactElement,
} from 'react'
import { InsideContainer } from '../platform/containerChildren.native'
import { Text as IOSText } from '../platform/generated/Controls.native'
import { Picker as IOSPicker } from '../platform/pickerChildren.native'
import { FieldContext, useFieldControl } from './fieldContext'
import {
  controlAttributes,
  renderPart,
  stateAttributes,
  textOf,
  type PartProps,
} from './parts'
import { changeDetails } from './primitives/changeDetails'
import {
  outOfView,
  usePartRegistry,
  useRegisteredPart,
  useRegistryValues,
  type PartRegistry,
} from './primitives/nativeParts'
import {
  listSelectItems,
  lookupItem,
  toValueList,
  type SelectItemProps,
  type SelectItems,
  type SelectItemState,
  type SelectLabelState,
  type SelectPopupProps,
  type SelectRootProps,
  type SelectScrollArrowState,
  type SelectTriggerState,
  type SelectValueChangeReason,
  type SelectValueProps,
} from './selectTypes'
import type { PickerWithChildrenProps } from '../platform/pickerChildren'

// ios: One's system picker (SwiftUI's Picker) with its automatic style, a menu
// that shows the selection and checks it, inside the Trigger's element. the
// system draws the button, the menu and the checkmark, so the list and trigger
// parts register their data through context and work inside any wrapper
// component. Groups and Separators add nothing, and the system reports no open
// or close. the picker is named by its Field or Label.

export type {
  SelectActions,
  SelectItemProps,
  SelectItemState,
  SelectItems,
  SelectLabelState,
  SelectOpenChangeDetails,
  SelectOpenChangeReason,
  SelectPopupProps,
  SelectPopupState,
  SelectRootProps,
  SelectScrollArrowState,
  SelectTriggerState,
  SelectValue,
  SelectValueChangeDetails,
  SelectValueChangeReason,
  SelectValueProps,
  SelectValueState,
} from './selectTypes'

type Option = { value: string; label: string; disabled: boolean }

function optionEqual(a: Option, b: Option) {
  return a.value === b.value && a.label === b.label && a.disabled === b.disabled
}

type SelectContextValue = {
  state: SelectTriggerState
  picker: ReactElement<PickerWithChildrenProps> | null
  items: SelectItems | undefined
  optionsRegistry: PartRegistry<Option>
  placeholderRegistry: PartRegistry<string>
  labelRegistry: PartRegistry<string>
}

const SelectContext = createContext<SelectContextValue | null>(null)
const ItemTextContext = createContext<PartRegistry<string> | null>(null)

function useSelect(part: string) {
  const select = use(SelectContext)
  if (!select) throw new Error(`Select.${part} must be inside Select.Root`)
  return select
}

const FILL = { width: '100%' }

// the web half's form, open and placement props have no system counterpart here
export function Root<Multiple extends boolean = false>(
  props: SelectRootProps<Multiple>,
): ReactElement
export function Root({
  value,
  defaultValue,
  onValueChange,
  multiple = false,
  items,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name,
  children,
}: SelectRootProps<boolean>) {
  if (multiple) throw new Error('Select multiple has no iOS system picker yet')
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const optionsRegistry = usePartRegistry<Option>()
  const placeholderRegistry = usePartRegistry<string>()
  const labelRegistry = usePartRegistry<string>()
  const registeredOptions = useRegistryValues(optionsRegistry)
  const placeholders = useRegistryValues(placeholderRegistry)
  const labels = useRegistryValues(labelRegistry)
  const options = useMemo(() => {
    if (registeredOptions.length > 0) return registeredOptions
    if (!items) return []
    return listSelectItems(items).map((item) => ({
      value: item.value,
      label: textOf(item.label).trim(),
      disabled: 'disabled' in item && item.disabled === true,
    }))
  }, [registeredOptions, items])
  const placeholder = placeholders[0] ?? ''
  const label = labels[0] ?? ''
  const [inner, setInner] = useState(() => toValueList(defaultValue) ?? [])
  // with no value the picker shows the placeholder, as SwiftUI titles an empty
  // selection by an option tagged with it
  const current = (toValueList(value) ?? inner)[0] ?? ''
  // the picker takes no focus, so a press on the Label does nothing
  useFieldControl(field, {
    id: undefined,
    name,
    value: current === '' ? null : current,
    required,
    disabled: disabledProp,
    labelable: true,
    input: () => null,
    focus: () => false,
  })
  const picker = useMemo(
    () =>
      current === '' || options.length > 0 ? (
        <IOSPicker
          selection={current}
          onSelectionChange={(next: string) => {
            if (readOnly || next === '') return
            const details = changeDetails<SelectValueChangeReason>('item-press')
            onValueChange?.(next, details)
            if (details.canceled) return
            setInner([next])
            field?.onChange(next)
          }}
          label={field?.labelText || label}
          style={FILL}
          swiftStyle={{
            labelsHidden: true,
            disabled: disabled || undefined,
            accessibilityHintWithText: field?.messageText,
          }}
        >
          {current === '' && (
            <IOSText key="" text={placeholder} swiftStyle={{ tag: '' }} />
          )}
          {options.map((option) => (
            <IOSText
              key={option.value}
              text={option.label}
              swiftStyle={{ tag: option.value, disabled: option.disabled || undefined }}
            />
          ))}
        </IOSPicker>
      ) : null,
    [current, options, readOnly, onValueChange, field, label, disabled, placeholder],
  )
  const context = useMemo<SelectContextValue>(
    () => ({
      state: { open: false, disabled, readOnly, placeholder: current === '' },
      picker,
      items,
      optionsRegistry,
      placeholderRegistry,
      labelRegistry,
    }),
    [
      disabled,
      readOnly,
      current,
      picker,
      items,
      optionsRegistry,
      placeholderRegistry,
      labelRegistry,
    ],
  )
  return <SelectContext value={context}>{children}</SelectContext>
}

export function Label(props: PartProps<SelectLabelState>) {
  const { state, labelRegistry } = useSelect('Label')
  useRegisteredPart(labelRegistry, textOf(props.children).trim(), Object.is)
  const { disabled } = state
  return renderPart('div', { disabled }, stateAttributes({ disabled }), props)
}

// the system's menu button is the trigger, so Trigger's children mount out of
// view to register Value's placeholder without painting over the picker
export function Trigger({ children, ...props }: PartProps<SelectTriggerState>) {
  const { state, picker } = useSelect('Trigger')
  const composed = use(InsideContainer)
  if (composed && !props.render) {
    const testID = props['data-testid']
    return (
      <>
        {children}
        {picker
          ? cloneElement(picker, {
              testID: testID === undefined ? undefined : String(testID),
              accessibilityLabel: props['aria-label'],
            })
          : null}
      </>
    )
  }
  return renderPart(
    'div',
    state,
    {
      ...controlAttributes,
      ...stateAttributes({
        disabled: state.disabled,
        readonly: state.readOnly,
        placeholder: state.placeholder,
      }),
      children: (
        <>
          <div style={outOfView} aria-hidden>
            {children}
          </div>
          {picker}
        </>
      ),
    },
    props,
  )
}

// registers its placeholder with Root; the system draws the chosen value
export function Value({ placeholder }: SelectValueProps) {
  const { placeholderRegistry } = useSelect('Value')
  useRegisteredPart(placeholderRegistry, textOf(placeholder ?? ''), Object.is)
  return null
}

export function Icon(_: PartProps<object>) {
  return null
}

// renders out of view so Item children mount and register their options
export function Popup({ children }: SelectPopupProps) {
  const composed = use(InsideContainer)
  if (composed) return <>{children}</>
  return (
    <div style={outOfView} aria-hidden>
      {children}
    </div>
  )
}

export function List({ children }: PartProps<object>) {
  return <>{children}</>
}

export function ScrollUpArrow(_: PartProps<SelectScrollArrowState>) {
  return null
}

export function ScrollDownArrow(_: PartProps<SelectScrollArrowState>) {
  return null
}

export function Item({ value, label, disabled = false, children }: SelectItemProps) {
  const { items, optionsRegistry } = useSelect('Item')
  const itemTextRegistry = usePartRegistry<string>()
  const itemText = useRegistryValues(itemTextRegistry).join('').trim()
  const listed = lookupItem(items, value)
  const resolved = (
    label ?? (typeof listed === 'string' ? listed : itemText || textOf(children))
  ).trim()
  useRegisteredPart(optionsRegistry, { value, label: resolved, disabled }, optionEqual)
  return (
    <ItemTextContext value={itemTextRegistry}>
      {typeof children === 'string' || typeof children === 'number' ? null : children}
    </ItemTextContext>
  )
}

export function ItemText({ children }: PartProps<SelectItemState>) {
  const registry = use(ItemTextContext)
  useRegisteredPart(registry, textOf(children).trim(), Object.is)
  return null
}

export function ItemIndicator(_: PartProps<SelectItemState>) {
  return null
}

export function Group({ children }: PartProps<object>) {
  return <>{children}</>
}

export function GroupLabel(_: PartProps<object>) {
  return null
}

export function Separator(_: PartProps<object>) {
  return null
}
