import { containerListeners, sendNativeContainer } from '../../ios/container-events'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import {
  isCheckable,
  isDateInput,
  isTextInput,
  type InputType,
} from '../../web/dom-input'
import {
  clearNativeTextInput,
  configureNativeTextInput,
  hasNativeTextInput,
} from '../native/dom-text-input'
import type { PeachCore, PeachNode } from '../../web/coreContract'

// the native control an input with no text mounts
const controls = new Map<
  PeachNode,
  'androidDateInput' | 'androidRangeInput' | 'androidCheckable'
>()
const selects = new Set<PeachNode>()

export function supportsAndroidInput(type: InputType) {
  return isTextInput(type) || isDateInput(type) || isCheckable(type) || type === 'range'
}

export const configureAndroidSelect: NonNullable<PeachCore['configureSelect']> = (
  node,
  spec,
  change,
) => {
  selects.add(node)
  containerListeners.set(node, ({ event, payload }) => {
    const { key, eventCount } = payload
    if (event === 'change' && typeof key === 'string' && typeof eventCount === 'number')
      change(key, eventCount)
  })
  const record = new ContainerRecord(ContainerKind.androidSelect)
    .flag(true)
    .string(spec.selection)
    .string(spec.label)
    .flag(spec.disabled)
    .number(spec.acknowledged)
    .count(spec.options.length)
  for (const option of spec.options)
    record.string(option.key).string(option.label).flag(option.disabled)
  sendNativeContainer(node, 'androidSelect', record.bytes())
}

export const configureAndroidInput: NonNullable<PeachCore['configureInput']> = (
  node,
  spec,
  _serialized,
  change,
  focus,
  selection,
  submit,
  paste,
) => {
  if (spec.kind === 'checkbox' || spec.kind === 'radio') {
    const kind = 'androidCheckable'
    if (hasNativeTextInput(node) || (controls.get(node) ?? kind) !== kind)
      clearAndroidInput(node)
    controls.set(node, kind)
    const record = new ContainerRecord(ContainerKind[kind])
      .flag(true)
      .flag(spec.kind === 'radio')
      .flag(spec.value)
      .flag(spec.disabled)
      .color(spec.tint)
    sendNativeContainer(node, kind, record.bytes())
    return
  }
  if (spec.kind === 'date' || spec.kind === 'range') {
    const kind = spec.kind === 'date' ? 'androidDateInput' : 'androidRangeInput'
    if (hasNativeTextInput(node) || (controls.get(node) ?? kind) !== kind)
      clearAndroidInput(node)
    controls.set(node, kind)
    containerListeners.set(node, ({ event, payload }) => {
      const { value, eventCount, revision } = payload
      if (
        event === 'change' &&
        typeof value === 'number' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      )
        change(value, eventCount, revision)
    })
    const record = new ContainerRecord(ContainerKind[kind])
      .flag(true)
      .number(spec.revision)
      .number(spec.acknowledged)
      .number(spec.value)
    if (spec.kind === 'date')
      record
        .optionalNumber(spec.min)
        .optionalNumber(spec.max)
        .string(spec.components)
        .string(spec.label)
    else
      record
        .number(spec.min)
        .number(spec.max)
        .number(spec.step)
        .string(spec.label)
        .string(spec.valueText)
        .color(spec.tint)
    sendNativeContainer(node, kind, record.flag(spec.disabled).bytes())
    return
  }
  if (!('focus' in spec)) return
  if (controls.has(node)) clearAndroidInput(node)
  configureNativeTextInput(node, spec, 'android', change, focus, selection, submit, paste)
}

export function clearAndroidInput(node: PeachNode) {
  if (selects.delete(node)) {
    containerListeners.delete(node)
    sendNativeContainer(
      node,
      'androidSelect',
      new ContainerRecord(ContainerKind.androidSelect).flag(false).bytes(),
    )
  }
  const control = controls.get(node)
  if (control) {
    controls.delete(node)
    containerListeners.delete(node)
    sendNativeContainer(
      node,
      control,
      new ContainerRecord(ContainerKind[control]).flag(false).bytes(),
    )
  }
  if (clearNativeTextInput(node)) __peachCall('textInputRelease', node)
}
