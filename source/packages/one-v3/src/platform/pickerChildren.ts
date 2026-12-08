import type { PickerProps } from './generated/controlTypes'
import type { ReactNode } from 'react'

// a picker's options: tagged text composed under the picker, the way SwiftUI's
// Picker content builder takes views. anything else throws.
interface PickerChildrenSlot {
  children?: ReactNode
}

export type PickerWithChildrenProps = PickerProps & PickerChildrenSlot
