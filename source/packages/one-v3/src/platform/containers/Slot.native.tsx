import { useContext } from 'react'
import { InsideContainer, containers, swiftStyleProps } from '../containerShared.native'
import NativeContainerSlot from '../specs/OneNativeContainerSlotNativeComponent.native'
import type { SlotProps } from '../generated/containerTypes'

export function Slot({
  height,
  width = 0,
  children,
  style,
  swiftStyle,
  ...props
}: SlotProps) {
  const inside = useContext(InsideContainer)
  if (!inside) throw new Error(`iOS.Slot must be a child of ${containers}`)
  if (!Number.isFinite(height) || height <= 0)
    throw new Error('iOS.Slot height must be a positive number')
  if (!Number.isFinite(width) || width < 0)
    throw new Error('iOS.Slot width must be a non-negative number')
  return (
    <NativeContainerSlot
      {...props}
      {...swiftStyleProps(swiftStyle)}
      style={style}
      height={height}
      width={width}
    >
      <InsideContainer value={false}>{children}</InsideContainer>
    </NativeContainerSlot>
  )
}
