import { domDisabled } from '../../web/dom-state'
import { domLabel } from '../../web/dom-text'
import { domControlName } from './dom-name'
import type { DOMSelectSpec } from '../../web/coreContract'
import type { PeachInstance } from '../../web/react-client'

type Option = DOMSelectSpec['options'][number] & {
  element: PeachInstance
  value: string
  selected: boolean
  hidden: boolean
}
type Selection = {
  option: PeachInstance | undefined
  // a script chose no option; it stays empty until the options change
  empty?: string
  acknowledged: number
  spec?: string
}

const selections = new WeakMap<PeachInstance, Selection>()

function collectOptions(instance: PeachInstance, options: Option[], hidden = false) {
  for (const child of instance.mounted) {
    const dom = child.dom
    if (!dom) continue
    if (dom.tag === 'optgroup') {
      collectOptions(child, options, hidden || !!dom.props.hidden)
    } else if (dom.tag === 'option') {
      const text = domLabel(child)
      options.push({
        element: child,
        key: child.node.toString(),
        label: dom.props.label || text,
        value: String(dom.props.value ?? text),
        disabled: domDisabled(child),
        selected: !!dom.props.selected,
        hidden: hidden || !!dom.props.hidden,
      })
    }
  }
}

function optionsOf(instance: PeachInstance) {
  const options: Option[] = []
  collectOptions(instance, options)
  return options
}

const optionKeys = (options: readonly Option[]) => options.map(({ key }) => key).join()

// the selection after a render: a controlled or first default value, else the
// option kept from before, else the last marked selected, else the first enabled
function resolve(instance: PeachInstance, options: readonly Option[]) {
  const props = instance.dom?.props
  const previous = selections.get(instance)
  const requested = props?.value ?? (previous ? undefined : props?.defaultValue)
  if (requested == null && previous?.empty === optionKeys(options)) return previous
  if (previous) previous.empty = undefined
  const option =
    requested == null
      ? previous
        ? options.find(({ element }) => element === previous.option)
        : options.findLast((option) => option.selected)
      : options.find((option) => option.value === String(requested))
  const state: Selection = previous ?? { option: undefined, acknowledged: 0 }
  state.option = (option ?? options.find((option) => !option.disabled))?.element
  selections.set(instance, state)
  return state
}

function selectionOf(instance: PeachInstance) {
  return selections.get(instance) ?? resolve(instance, optionsOf(instance))
}

export function domSelectOptions(instance: PeachInstance): PeachInstance[] {
  return optionsOf(instance).map(({ element }) => element)
}

export function domSelectValue(instance: PeachInstance): string {
  const selected = selectionOf(instance).option
  return optionsOf(instance).find(({ element }) => element === selected)?.value ?? ''
}

export function domSelectedIndex(instance: PeachInstance): number {
  const selected = selectionOf(instance).option
  return optionsOf(instance).findIndex(({ element }) => element === selected)
}

export function domOptionValue(option: PeachInstance) {
  const props = option.dom?.props
  return String(props?.value ?? domLabel(option))
}

export function domOptionSelected(select: PeachInstance, option: PeachInstance) {
  return selectionOf(select).option === option
}

// a script's choice: an option, no option, or the default after deselecting;
// no event fires
export function writeDOMSelect(
  instance: PeachInstance,
  choice: PeachInstance | 'none' | 'default',
  dispatchChange: () => void,
) {
  const state = selectionOf(instance)
  if (choice === 'none') {
    state.option = undefined
    state.empty = optionKeys(optionsOf(instance))
  } else {
    state.option = choice === 'default' ? undefined : choice
    state.empty = undefined
    if (choice === 'default') {
      selections.delete(instance)
      const fresh = resolve(instance, optionsOf(instance))
      fresh.acknowledged = state.acknowledged
    }
  }
  commitDOMSelect(instance, dispatchChange)
}

export function releaseDOMSelect(instance: PeachInstance) {
  if (selections.delete(instance))
    instance.container.core.clearDOMControl?.(instance.node)
}

export function commitDOMSelect(instance: PeachInstance, dispatchChange: () => void) {
  const core = instance.container.core
  const props = instance.dom?.props
  if (!props) return
  const options = optionsOf(instance)
  const state = resolve(instance, options)
  if (!core.configureSelect) return
  // a hidden option stays in the list, disabled, while it is the one the field shows
  const shown = options
    .filter((option) => !option.hidden || option.element === state.option)
    .map((option) => ({ ...option, disabled: option.disabled || option.hidden }))
  const spec: DOMSelectSpec = {
    options: shown.map(({ key, label, disabled }) => ({ key, label, disabled })),
    selection: state.option?.node.toString() ?? '',
    ...domControlName(instance),
    id: props.id ?? '',
    disabled: domDisabled(instance) || !shown.length,
    acknowledged: state.acknowledged,
  }
  const serialized = JSON.stringify(spec)
  if (serialized === state.spec) return
  state.spec = serialized
  core.configureSelect(instance.node, spec, (key, eventCount) => {
    if (!selections.has(instance) || eventCount <= state.acknowledged) return
    state.acknowledged = eventCount
    const option = shown.find((option) => option.key === key && !option.disabled)
    if (option && !domDisabled(instance) && option.element !== state.option) {
      state.option = option.element
      dispatchChange()
    }
    if (selections.has(instance)) commitDOMSelect(instance, dispatchChange)
  })
}
