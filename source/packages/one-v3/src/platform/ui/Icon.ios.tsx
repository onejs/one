import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { cloneElement, isValidElement } from 'react'
import { systemColor } from '../color/systemColor.ios'
import { Image } from '../generated/Controls.native'
import { iconColorRoles } from './iconRoles'
import type { ViewStyle } from '../../style/nativeStyleTypes'
import type { ImageProps } from '../generated/controlTypes'
import type { IconProps } from './iconTypes'

// the semantic colors SwiftUI's roles name, as platform colors a foreground
// style carries. accent stays dynamic: it rides foregroundColor, which
// resolves the app and ancestor accent instead of freezing a blue.
const roleColors = {
  primary: systemColor.label,
  secondary: systemColor.secondaryLabel,
  tertiary: systemColor.tertiaryLabel,
  accent: undefined,
  danger: systemColor.systemRed,
} as const

export function Icon({ icons, colorRole, color }: IconProps) {
  if (!isValidElement<ImageProps>(icons.ios) || icons.ios.type !== Image)
    throw new Error('UI.Icon icons.ios must be a iOS.Image element')
  const role = color === undefined ? (colorRole ?? 'primary') : undefined
  if (role && !iconColorRoles.includes(role))
    throw new Error('UI.Icon colorRole must be a one/ui icon color role')

  // the icon's sizes also set its React Native frame, which a native state cannot feed.
  const {
    fontSize,
    width: swiftWidth,
    height: swiftHeight,
  } = icons.ios.props.swiftStyle ?? {}
  if (
    (fontSize !== undefined && typeof fontSize !== 'number') ||
    (swiftWidth !== undefined && typeof swiftWidth !== 'number') ||
    (swiftHeight !== undefined && typeof swiftHeight !== 'number')
  )
    throw new Error('UI.Icon swiftStyle sizes must be numbers')
  const fallbackSize = fontSize ?? 24
  const style = [
    {
      width: swiftWidth ?? fallbackSize,
      height: swiftHeight ?? fallbackSize,
    },
    icons.ios.props.style,
  ]
  const { width, height } = flattenStyleObject<ViewStyle>(style) ?? {}
  const roleColor = role ? roleColors[role] : undefined
  return cloneElement(icons.ios, {
    style,
    // standalone SwiftUI images report their intrinsic height back to Yoga.
    // give both layouts the same frame so measurement preserves the icon size.
    swiftStyle: {
      ...icons.ios.props.swiftStyle,
      fontSize: fallbackSize,
      width: typeof width === 'number' ? width : swiftWidth,
      height: typeof height === 'number' ? height : swiftHeight,
      foregroundStyle: color ?? roleColor,
      foregroundColor: role === 'accent' ? 'accentColor' : undefined,
    },
  })
}

export type { IconColorRole, IconElements, IconProps } from './iconTypes'
