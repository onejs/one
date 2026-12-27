import { containerListeners, type ContainerEvent } from '../../ios/container-events'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import { swiftUIRecord, type SwiftUIRecordHeader } from '../../ios/swift-ui-record'
import { swiftUILayout } from './swift-ui-layout'
import type { DOMSelectSpec, PeachCore, PeachNode } from '../../web/coreContract'
import type { DOMInputSpec } from '../../web/dom-input'
import type { DOMProgressSpec } from '../web/dom-progress'

type ControlHeader = Pick<SwiftUIRecordHeader, 'accessibility' | 'swiftStyle'> & {
  dom?: SwiftUIRecordHeader['dom']
}

export function configureControl(
  node: PeachNode,
  control: string,
  header: ControlHeader,
  props: object,
  onEvent?: (event: ContainerEvent) => void,
) {
  const layout = swiftUILayout(control)
  if (!layout) throw new Error(`SwiftUI control ${control} is not linked`)
  if (onEvent) containerListeners.set(node, onEvent)
  __peachCall(
    'container',
    node,
    'swiftUI',
    swiftUIRecord(
      layout.props,
      {
        ...header,
        control,
        intrinsicHeight: false,
        boundedHeight: true,
        dom: header.dom ?? {},
      },
      props,
    ),
  )
}

export function configureProgress(node: PeachNode, spec: DOMProgressSpec) {
  configureControl(
    node,
    'OneNativeProgressView',
    {
      dom: { replaced: true },
      swiftStyle: { tint: spec.tint },
      accessibility: {
        identifier: spec.id,
        label: spec.label,
        hint: spec.hint,
        value: spec.valueText,
      },
    },
    { label: '', value: spec.value, total: spec.max, indeterminate: spec.indeterminate },
  )
}

export const configureDisclosure: NonNullable<PeachCore['configureDisclosure']> = (
  node,
  spec,
  change,
) => {
  const changeEvent = 'onNativeDisclosureGroupIsExpandedChange'
  configureControl(
    node,
    'OneNativeDisclosureGroup',
    { accessibility: { identifier: spec.id, label: spec.accessibilityLabel } },
    {
      label: spec.label,
      isExpanded: spec.open,
      acknowledgedEvent: spec.acknowledged,
      revision: spec.revision,
    },
    ({ event, payload }) => {
      const { value, eventCount, revision } = payload
      if (
        event === changeEvent &&
        typeof value === 'boolean' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      )
        change(value, eventCount, revision)
    },
  )
}

export function configureSelect(
  node: PeachNode,
  spec: DOMSelectSpec,
  change: (key: string, eventCount: number) => void,
) {
  const changeEvent = 'onNativePickerValueChange'
  configureControl(
    node,
    'OneNativePicker',
    {
      dom: { options: spec.options },
      accessibility: {
        identifier: spec.id,
        label: spec.label,
        hint: spec.hint,
        value: spec.options.find((option) => option.key === spec.selection)?.label,
      },
      swiftStyle: { sdkModifiers: JSON.stringify([['disabled', String(spec.disabled)]]) },
    },
    {
      value: spec.selection,
      label: '',
      acknowledgedEvent: spec.acknowledged,
      revision: 0,
    },
    ({ event, payload }) => {
      const { value, eventCount } = payload
      if (
        event === changeEvent &&
        typeof value === 'string' &&
        typeof eventCount === 'number'
      )
        change(value, eventCount)
    },
  )
}

const inputControls = {
  checkbox: { control: 'OneNativeSystemSwitch', event: 'toggleChanged' },
  radio: { control: 'OneNativeSystemRadio', event: undefined },
  color: { control: 'OneNativeSystemColorPicker', event: 'onSystemColorChange' },
  date: { control: 'OneNativeSystemDatePicker', event: 'onSystemDateChange' },
  range: { control: 'OneNativeSystemSlider', event: 'onSystemSliderChange' },
}

export function configureInput(
  node: PeachNode,
  spec: DOMInputSpec,
  _serialized: string,
  change: (
    value: string | number | boolean,
    eventCount: number,
    revision: number,
  ) => void,
  focusChange: (focused: boolean, eventCount: number, revision: number) => void,
  selectionChange: (start: number, end: number, revision: number) => void,
) {
  if ('focus' in spec) {
    containerListeners.set(node, ({ event, payload }) => {
      const { start, end, value, eventCount, revision } = payload
      if (typeof revision !== 'number') return
      if (event === 'selection' && typeof start === 'number' && typeof end === 'number')
        selectionChange(start, end, revision)
      else if (
        event === 'focus' &&
        typeof value === 'boolean' &&
        typeof eventCount === 'number'
      )
        focusChange(value, eventCount, revision)
    })
    // text_control_record.h
    const record = new ContainerRecord(ContainerKind.textControl)
      .string(spec.kind)
      .string(spec.type)
      .string(spec.id)
      .string(spec.label)
      .string(spec.hint)
      .flag(spec.disabled)
      .color(spec.tint)
      .string(spec.value)
      .string(spec.placeholder)
      .flag(spec.cssPlaceholder)
      .flag(spec.focus.value)
      .number(spec.focus.revision)
      .number(spec.selection.start)
      .number(spec.selection.end)
      .number(spec.selection.revision)
      .number(spec.fontSize)
      .optionalNumber(spec.lineHeight)
      .color(spec.textColor)
      .flag(spec.cssTextStyle)
      .string(spec.inputMode)
      .string(spec.enterKeyHint)
      .string(spec.autoComplete)
      .optionalNumber(spec.keyboardDismissOffset)
      .string(spec.autoCapitalize)
      .optionalFlag(spec.autoCorrect)
      .optionalFlag(spec.spellCheck)
      .flag(spec.readOnly)
    __peachCall('container', node, 'domText', record.bytes())
    return
  }
  const { control, event: changeEvent } = inputControls[spec.kind]
  let fields: Record<string, unknown>
  switch (spec.kind) {
    case 'checkbox':
      fields = {
        acknowledged: spec.acknowledged,
        hidesLabel: true,
        tint: spec.tint,
        checkbox: !spec.isSwitch,
      }
      break
    case 'radio':
      fields = { tint: spec.tint }
      break
    case 'range': {
      const [
        thumbWidth,
        thumbHeight,
        thumbRadiusX,
        thumbRadiusY,
        thumbBorderWidth,
        thumbColor,
        thumbBorderColor,
        thumbOpacity,
      ] = spec.thumb ?? []
      fields = {
        minimum: spec.min,
        maximum: spec.max,
        step: spec.step,
        ticks: false,
        tint: spec.tint,
        hidesTrack: spec.hidesTrack,
        drawsThumb: !!spec.thumb,
        thumbWidth,
        thumbHeight,
        thumbRadiusX,
        thumbRadiusY,
        thumbBorderWidth,
        thumbColor,
        thumbBorderColor,
        thumbOpacity,
      }
      break
    }
    case 'date':
      fields = {
        minimum: spec.min ?? -62135769600000,
        maximum: spec.max ?? 64092211200000,
        components: spec.components,
      }
      break
    case 'color':
      fields = {}
      break
  }
  configureControl(
    node,
    control,
    {
      accessibility: {
        identifier: spec.id,
        label: spec.label,
        hint: spec.hint,
        value: spec.kind === 'range' ? spec.valueText : undefined,
      },
    },
    {
      ...fields,
      value: spec.value,
      label: spec.label ?? '',
      hint: spec.hint ?? '',
      disabled: spec.disabled,
      acknowledgedEvent: spec.acknowledged,
      revision: spec.revision,
    },
    ({ event, payload }) => {
      const { value, eventCount, revision } = payload
      if (typeof eventCount !== 'number' || typeof revision !== 'number') return
      if (
        event === changeEvent &&
        (typeof value === 'string' ||
          typeof value === 'number' ||
          typeof value === 'boolean')
      )
        change(value, eventCount, revision)
    },
  )
}

export function clearControl(node: PeachNode) {
  containerListeners.delete(node)
  __peachCall('clearControl', node)
}
