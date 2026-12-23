import type { SFSymbolName } from '../platform/generated/sfSymbolNames'
import type { SDKHandle } from '../platform/sdk/wire'
import type { ViewProps } from '../style/nativeStyleTypes'
import type { ReactElement } from 'react'

type CommandMenuItem =
  | { kind: 'action'; id: string; label: string }
  | { kind: 'separator' }
  | { kind: 'submenu'; label: string; items: CommandMenuItem[] }

export type AppCommandsConfig = {
  bindings: { id: string; key: string; context?: string | null }[]
  menus: { label: string; items: CommandMenuItem[] }[]
}

export type MacButtonProps = ViewProps & {
  title: string
  systemImage?: string
  disabled?: boolean
  bordered?: boolean
  prominent?: boolean
  // NSButton.bezelStyle
  bezelStyle?: 'push' | 'glass'
  // NSControl.borderShape; a prominent button defaults to capsule
  borderShape?: 'automatic' | 'capsule' | 'roundedRectangle' | 'circle'
  onPress?: () => void
}

export type MacSelectionEvent = { selectedIndex: number; revision: number }

export type MacSelectionProps = ViewProps & {
  labels: readonly string[]
  systemImages?: readonly SFSymbolName[]
  selectedIndex: number
  disabled?: boolean
  controlRole?: 'automatic' | 'tabs' | 'valueSelection'
  distribution?: 'fill' | 'fillEqually' | 'fillProportionally'
  borderShape?: 'automatic' | 'capsule' | 'roundedRectangle'
  revision?: number
  onChange?(event: MacSelectionEvent): void
}

export type MacToggleEvent = { isOn: boolean; revision: number }

export type MacToggleProps = ViewProps & {
  label: string
  isOn: boolean
  revision?: number
  onIsOnChange?(event: MacToggleEvent): void
}

export type MacImageProps = ViewProps & {
  systemName: string
  size?: number
  tintColor?: string
}

export type AppKitViewProps = Pick<ViewProps, 'style' | 'testID'> & {
  view: SDKHandle & { readonly $type: { 'c:objc(cs)NSView': true } }
  // increase when the view's size changes to measure it again
  measureRevision?: number
}

export type MacControls = Readonly<{
  AppKitView(props: AppKitViewProps): ReactElement
  AppCommands: {
    configure(config: AppCommandsConfig): void
    addListener(receive: (id: string) => void): () => void
  }
  Button(props: MacButtonProps): ReactElement
  Image(props: MacImageProps): ReactElement
  PopUpButton(
    props: Omit<
      MacSelectionProps,
      'controlRole' | 'systemImages' | 'distribution' | 'borderShape'
    >,
  ): ReactElement
  SegmentedControl(props: MacSelectionProps): ReactElement
  Toggle(props: MacToggleProps): ReactElement
}>
