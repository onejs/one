import { NativeSheet, NativeSheetContent } from '@one/runtime/ios/native-sheet'
import {
  FullScreenCover as Cover,
  Sheet as SheetControl,
  type SheetHost,
} from './sheetControls'
import { swiftSystemVersion } from './swiftSystemVersion.ios'
import type { FullScreenCoverProps, SheetProps } from './generated/sheetTypes'

const host = {
  Root: NativeSheet,
  Content: NativeSheetContent,
  version: swiftSystemVersion,
} satisfies SheetHost

export function Sheet(props: Omit<SheetProps, 'ref'>) {
  return <SheetControl {...props} host={host} />
}

export function FullScreenCover(props: Omit<FullScreenCoverProps, 'ref'>) {
  return <Cover {...props} host={host} />
}
