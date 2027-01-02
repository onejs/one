import { getDefaultHeaderHeight as headerHeight } from '@react-navigation/elements'
import { processColor, type ColorValue } from 'react-native'
import type * as current from './native-stack-version'

// 7 reads the orientation from a layout
export const getDefaultHeaderHeight: typeof current.getDefaultHeaderHeight = ({
  landscape,
  modalPresentation,
  topInset,
}) =>
  Reflect.apply(headerHeight, undefined, [
    landscape ? { width: 2, height: 1 } : { width: 1, height: 2 },
    modalPresentation,
    topInset,
  ])

// black on a light badge and white on a dark one (useHeaderConfigProps), by the color
// package's luminance
export function badgeForeground(background: ColorValue) {
  const value = processColor(background)
  if (typeof value !== 'number') return 'white'
  const red = (value >>> 16) & 255
  const green = (value >>> 8) & 255
  const blue = value & 255
  return 2126 * red + 7152 * green + 722 * blue < 1_280_000 ? 'white' : 'black'
}

// 7 leaves a covered screen running
export const coveredScreens = 'none'
