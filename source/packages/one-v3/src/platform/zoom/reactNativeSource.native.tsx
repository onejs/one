import { View } from 'react-native'
import { ZoomTransitionSource } from './index.native'
import { ZoomPresentation } from './layer'
import type { ZoomSourceProps } from './registry'

const hug = {
  display: 'flex',
  flexDirection: 'column',
  alignSelf: 'flex-start',
  maxWidth: '100%',
} as const

export function ZoomSource({ id, children }: ZoomSourceProps) {
  return (
    <ZoomTransitionSource identifier={id}>
      <View style={hug}>{children}</View>
    </ZoomTransitionSource>
  )
}

export const Zoom = Object.freeze({ Source: ZoomSource, Presentation: ZoomPresentation })
