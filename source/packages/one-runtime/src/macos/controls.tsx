import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import {
  accessibilityAction,
  nativeAccessibility,
} from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { style, type StyleEntry } from '@one/runtime/web/client'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useRef } from 'react'
import type { ViewProps } from '@one/runtime/native/view-props'

type Button = {
  kind: 'button'
  title: string
  systemImage?: string
  disabled?: boolean
  bordered?: boolean
  prominent?: boolean
  bezelStyle?: 'push' | 'glass'
  borderShape?: 'automatic' | 'capsule' | 'roundedRectangle' | 'circle'
  onPress(): void
}
type Selection = {
  kind: 'segments' | 'picker'
  labels: readonly string[]
  systemImages?: readonly string[]
  controlRole?: 'automatic' | 'tabs' | 'valueSelection'
  distribution?: 'fill' | 'fillEqually' | 'fillProportionally'
  borderShape?: 'automatic' | 'capsule' | 'roundedRectangle'
  value: number
  acknowledged: number
  revision: number
  disabled?: boolean
  onChange(value: number, count: number, revision: number): void
}
type Toggle = {
  kind: 'toggle'
  label: string
  value: number
  acknowledged: number
  revision: number
  onChange(value: number, count: number, revision: number): void
}
type Props = (Button | Selection | Toggle) & {
  style?: readonly StyleEntry[]
  nativeProps?: ViewProps
}
function controlRecord(control: Button | Selection | Toggle) {
  const record = new ContainerRecord(ContainerKind.macControl).choice(
    ['button', 'segments', 'picker', 'toggle'],
    control.kind,
  )
  if (control.kind === 'button') {
    return record
      .string(control.title)
      .string(control.systemImage)
      .flag(control.disabled)
      .flag(control.bordered !== false)
      .flag(control.prominent)
      .choice(['push', 'glass'], control.bezelStyle)
      .choice(
        ['automatic', 'capsule', 'roundedRectangle', 'circle'],
        control.borderShape ?? (control.prominent ? 'capsule' : 'automatic'),
      )
      .bytes()
  }
  record.number(control.value).number(control.acknowledged).number(control.revision)
  if ('label' in control) return record.string(control.label).bytes()
  record
    .flag(control.disabled)
    .choice(['automatic', 'tabs', 'valueSelection'], control.controlRole)
    .choice(['fill', 'fillEqually', 'fillProportionally'], control.distribution)
    .choice(['automatic', 'capsule', 'roundedRectangle'], control.borderShape)
    .count(control.labels.length)
  for (const label of control.labels) record.string(label)
  record.count(control.systemImages?.length ?? 0)
  for (const image of control.systemImages ?? []) record.string(image)
  return record.bytes()
}

export const MacControl = forwardRef<unknown, Props>(
  function MacControl(props, forwarded) {
    const ref = useRef<PeachInstance>(null)
    useImperativeHandle(forwarded, () => nativeRef(ref.current!), [])
    const { nativeProps: view, style: controlStyle, ...control } = props
    return (
      <NativeLeaf
        ref={ref}
        style={controlStyle ?? (view ? undefined : [style.point('height', 32)])}
        rnStyle={!controlStyle && view ? view.style : undefined}
        nativeContainer={{
          kind: 'macControl',
          payload: controlRecord(control),
          onEvent({ event, payload }) {
            if (props.kind === 'button') {
              if (event === 'press') props.onPress()
            } else if (event === 'change') {
              const { value, count, revision } = payload
              if (
                typeof value === 'number' &&
                typeof count === 'number' &&
                typeof revision === 'number'
              )
                props.onChange(value, count, revision)
            }
          },
        }}
        accessibility={view ? nativeAccessibility(view) : undefined}
        onAccessibilityAction={
          view ? (event) => accessibilityAction(view, event.action) : undefined
        }
        onFrame={
          view?.onLayout
            ? (event) =>
                view.onLayout?.({
                  target: ref.current,
                  currentTarget: ref.current,
                  nativeEvent: { layout: event.frame },
                })
            : undefined
        }
      />
    )
  },
)

type NativeButtonProps = ViewProps &
  Omit<Button, 'kind' | 'onPress'> & {
    onButtonPress?: (event: { nativeEvent: Record<string, never> }) => void
  }
export const NativeMacButton = forwardRef<unknown, NativeButtonProps>(
  function NativeMacButton(props, ref) {
    return (
      <MacControl
        ref={ref}
        nativeProps={props}
        kind="button"
        title={props.title}
        systemImage={props.systemImage}
        disabled={props.disabled}
        bordered={props.bordered}
        prominent={props.prominent}
        bezelStyle={props.bezelStyle}
        borderShape={props.borderShape}
        onPress={() => props.onButtonPress?.({ nativeEvent: {} })}
      />
    )
  },
)

type NativeSelectionProps = ViewProps & {
  labels: readonly string[]
  systemImages?: readonly string[]
  selectedIndex: number
  acknowledgedEvent: number
  revision: number
  disabled?: boolean
  controlRole?: Selection['controlRole']
  distribution?: Selection['distribution']
  borderShape?: Selection['borderShape']
  onSelectedIndexChange?: (event: {
    nativeEvent: { selectedIndex: number; eventCount: number; revision: number }
  }) => void
}
function selection(kind: Selection['kind']) {
  return forwardRef<unknown, NativeSelectionProps>(
    function NativeMacSelection(props, ref) {
      return (
        <MacControl
          ref={ref}
          nativeProps={props}
          kind={kind}
          labels={props.labels}
          systemImages={props.systemImages}
          value={props.selectedIndex}
          acknowledged={props.acknowledgedEvent}
          revision={props.revision}
          disabled={props.disabled}
          controlRole={props.controlRole}
          distribution={props.distribution}
          borderShape={props.borderShape}
          onChange={(selectedIndex, eventCount, revision) =>
            props.onSelectedIndexChange?.({
              nativeEvent: { selectedIndex, eventCount, revision },
            })
          }
        />
      )
    },
  )
}
export const NativeMacSegmentedControl = selection('segments')
export const NativeMacPopUpButton = selection('picker')

type NativeToggleProps = ViewProps & {
  label: string
  isOn: boolean
  acknowledgedEvent: number
  revision: number
  onIsOnChange?: (event: {
    nativeEvent: { isOn: boolean; eventCount: number; revision: number }
  }) => void
}
export const NativeMacToggle = forwardRef<unknown, NativeToggleProps>(
  function NativeMacToggle(props, ref) {
    return (
      <MacControl
        ref={ref}
        nativeProps={props}
        kind="toggle"
        label={props.label}
        value={Number(props.isOn)}
        acknowledged={props.acknowledgedEvent}
        revision={props.revision}
        onChange={(isOn, eventCount, revision) =>
          props.onIsOnChange?.({
            nativeEvent: { isOn: Boolean(isOn), eventCount, revision },
          })
        }
      />
    )
  },
)
