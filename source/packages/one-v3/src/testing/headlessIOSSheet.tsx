import { NativeSheet, NativeSheetContent } from '@one/runtime/ios/native-sheet'
import {
  FullScreenCover as Cover,
  Sheet as SheetControl,
  type SheetHost,
} from '../platform/sheetControls'
import { swiftSystemVersion } from '../platform/swiftSystemVersion.ios'
import type { FullScreenCoverProps, SheetProps } from '../platform/generated/sheetTypes'
import type { ComponentProps } from 'react'

const LAYER = { position: 'fixed', left: 0, top: 0, zIndex: 2147483647 } as const

// uikit presents a sheet outside the page, so no box there covers or clips it
function Root(props: ComponentProps<typeof NativeSheet>) {
  return (
    <div style={LAYER}>
      <NativeSheet {...props} />
    </div>
  )
}

const host = {
  Root,
  Content: NativeSheetContent,
  version: swiftSystemVersion,
} satisfies SheetHost

export function Sheet(props: Omit<SheetProps, 'ref'>) {
  return <SheetControl {...props} host={host} />
}

export function FullScreenCover(props: Omit<FullScreenCoverProps, 'ref'>) {
  return <Cover {...props} host={host} />
}
