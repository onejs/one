import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  NativeMacButton,
  NativeMacPopUpButton,
  NativeMacSegmentedControl,
  NativeMacToggle,
} from '@one/runtime/macos/controls'
import { NativeSystemImage } from '@one/runtime/macos/system-image'
import { listenToDeviceEvent } from '@one/runtime/native/device-events'
import { useControlled, type ControlledEvent } from '../platform/controlled'
import { AppKitView } from './appKitView'
import type { ViewStyle } from '../style/nativeStyleTypes'
import type {
  AppCommandsConfig,
  MacButtonProps,
  MacControls,
  MacImageProps,
  MacSelectionEvent as SelectionEvent,
  MacSelectionProps as SelectionProps,
  MacToggleEvent as ToggleEvent,
  MacToggleProps as ToggleProps,
} from './macControlTypes'

function Button({ onPress, ...props }: MacButtonProps) {
  return <NativeMacButton {...props} onButtonPress={onPress} />
}

function MacSelection({
  control: Control,
  onChange,
  revision,
  ...props
}: SelectionProps & {
  control: typeof NativeMacSegmentedControl | typeof NativeMacPopUpButton
}) {
  const { selectedIndex, labels, systemImages, controlRole, distribution, borderShape } =
    props
  if (
    !Number.isInteger(selectedIndex) ||
    selectedIndex < -1 ||
    selectedIndex >= labels.length
  )
    throw new Error('selectedIndex must be -1 or an index in labels')
  if (systemImages !== undefined && systemImages.length !== labels.length)
    throw new Error('systemImages must have the same length as labels')
  if (
    controlRole !== undefined &&
    controlRole !== 'automatic' &&
    controlRole !== 'tabs' &&
    controlRole !== 'valueSelection'
  )
    throw new TypeError('controlRole must be automatic, tabs or valueSelection')
  if (
    distribution !== undefined &&
    distribution !== 'fill' &&
    distribution !== 'fillEqually' &&
    distribution !== 'fillProportionally'
  )
    throw new TypeError('distribution must be fill, fillEqually or fillProportionally')
  if (
    borderShape !== undefined &&
    borderShape !== 'automatic' &&
    borderShape !== 'capsule' &&
    borderShape !== 'roundedRectangle'
  )
    throw new TypeError('borderShape must be automatic, capsule or roundedRectangle')
  const binding = useControlled<ControlledEvent & SelectionEvent>((event) => {
    onChange?.({ selectedIndex: event.selectedIndex, revision: event.revision })
  }, revision)
  return (
    <Control
      {...props}
      revision={binding.revision}
      acknowledgedEvent={binding.acknowledgedEvent}
      onSelectedIndexChange={({
        nativeEvent,
      }: {
        nativeEvent: ControlledEvent & SelectionEvent
      }) => binding.onNativeChange(nativeEvent)}
    />
  )
}

function SegmentedControl(props: SelectionProps) {
  return <MacSelection control={NativeMacSegmentedControl} {...props} />
}

function PopUpButton(
  props: Omit<
    SelectionProps,
    'controlRole' | 'systemImages' | 'distribution' | 'borderShape'
  >,
) {
  return <MacSelection control={NativeMacPopUpButton} {...props} />
}

function Toggle({ onIsOnChange, revision, ...props }: ToggleProps) {
  const binding = useControlled<ControlledEvent & ToggleEvent>((event) => {
    onIsOnChange?.({ isOn: event.isOn, revision: event.revision })
  }, revision)
  return (
    <NativeMacToggle
      {...props}
      revision={binding.revision}
      acknowledgedEvent={binding.acknowledgedEvent}
      onIsOnChange={({ nativeEvent }: { nativeEvent: ControlledEvent & ToggleEvent }) =>
        binding.onNativeChange(nativeEvent)
      }
    />
  )
}

function Image({
  systemName,
  size = 16,
  accessibilityLabel,
  accessible = !!accessibilityLabel,
  style,
  ...props
}: MacImageProps) {
  if (typeof systemName !== 'string' || !systemName)
    throw new Error('macOS.Image needs a systemName')
  if (!Number.isFinite(size) || size <= 0)
    throw new Error('macOS.Image size must be a positive finite number')
  const { width, height } = flattenStyleObject<ViewStyle>(style) ?? {}
  return (
    <NativeSystemImage
      {...props}
      style={style}
      systemName={systemName}
      size={size}
      fitToBounds={width != null && height != null}
      accessibilityRole="image"
      accessibilityLabel={accessibilityLabel}
      accessible={accessible}
    />
  )
}

type AppCommandListener = (id: string) => void

function commandModule(): {
  configure(config: AppCommandsConfig): void
  setListening(listening: boolean): void
} {
  const module: unknown = globalThis.nativeModuleProxy.OneMacAppCommands
  if (!module || typeof module !== 'object')
    throw new Error('AppKit app commands are unavailable')
  const configure: unknown = Reflect.get(module, 'configure')
  const setListening: unknown = Reflect.get(module, 'setListening')
  if (typeof configure !== 'function' || typeof setListening !== 'function')
    throw new Error('AppKit app commands are unavailable')
  return {
    configure(config) {
      configure.call(module, config)
    },
    setListening(listening) {
      setListening.call(module, listening)
    },
  }
}

const listeners = new Set<{ receive: AppCommandListener }>()
let detach: (() => boolean) | undefined
const AppCommands = {
  configure(config: AppCommandsConfig) {
    commandModule().configure(config)
  },
  addListener(receive: AppCommandListener) {
    if (typeof receive !== 'function')
      throw new TypeError('AppCommands.addListener expects a function')
    const entry = { receive }
    if (!detach) {
      commandModule().setListening(true)
      detach = listenToDeviceEvent('oneMacAppCommand', (value) => {
        if (typeof value !== 'string') return
        for (const current of [...listeners])
          if (listeners.has(current)) current.receive(value)
      })
    }
    listeners.add(entry)
    return () => {
      if (!listeners.delete(entry) || listeners.size) return
      detach?.()
      detach = undefined
      commandModule().setListening(false)
    }
  },
}

export const macOS: MacControls = Object.freeze({
  AppKitView,
  AppCommands,
  Button,
  Image,
  PopUpButton,
  SegmentedControl,
  Toggle,
})
