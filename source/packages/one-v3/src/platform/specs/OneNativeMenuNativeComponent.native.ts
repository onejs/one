import { codegenNativeComponent, type CodegenTypes, type ViewProps } from 'react-native'

export type NativeMenuItem = Readonly<{
  parentId: string
  type: string
  id: string
  title: string
  systemImage: string
  role: string
  disabled: boolean
  hidden: boolean
  help: string
  controlGroupStyle: string
  values: ReadonlyArray<boolean>
  selection: string
  menuOrder: string
  menuActionDismissBehavior: string
}>
interface NativeProps extends ViewProps {
  items: ReadonlyArray<NativeMenuItem>
  triggerLabel: string
  disabled: boolean
  hasPrimaryAction: boolean
  menuOrder: string
  menuActionDismissBehavior: string
  presentation: string
  acknowledgedEvent: CodegenTypes.Int32
  revision: CodegenTypes.Int32
  pickerAcknowledgedEvent: CodegenTypes.Int32
  onNativeMenuAction?: CodegenTypes.DirectEventHandler<Readonly<{ id: string }>>
  onNativeMenuPrimaryAction?: CodegenTypes.DirectEventHandler<Readonly<{ kind: string }>>
  onNativeMenuValueChange?: CodegenTypes.DirectEventHandler<
    Readonly<{
      id: string
      value: boolean
      sourceIndex: CodegenTypes.Int32
      eventCount: CodegenTypes.Int32
      revision: CodegenTypes.Int32
    }>
  >
  onNativeMenuPickerChange?: CodegenTypes.DirectEventHandler<
    Readonly<{
      id: string
      value: string
      eventCount: CodegenTypes.Int32
      revision: CodegenTypes.Int32
    }>
  >
}
export default codegenNativeComponent<NativeProps>('OneNativeMenu')
