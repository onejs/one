import { Platform } from 'react-native'
import {
  FullScreenCover as Cover,
  Sheet as SheetControl,
  type SheetHost,
} from './sheetControls'
import NativeContent from './specs/OneNativeSheetContentNativeComponent.native'
import NativeSheet from './specs/OneNativeSheetNativeComponent.native'
import type { FullScreenCoverProps, SheetProps } from './generated/sheetTypes'

export { SheetAppearanceContext } from './sheetControls'

const host = {
  Root: NativeSheet,
  Content: NativeContent,
  version: () => Number.parseFloat(String(Platform.Version)),
} satisfies SheetHost

export function Sheet(props: SheetProps) {
  return <SheetControl {...props} host={host} />
}

export function FullScreenCover(props: FullScreenCoverProps) {
  return <Cover {...props} host={host} />
}
