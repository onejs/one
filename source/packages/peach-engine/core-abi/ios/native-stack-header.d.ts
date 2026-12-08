declare module '@react-navigation/native-stack/animated-header-context' {
  import type { Context } from 'react'
  import type { useAnimatedHeaderHeight } from '@react-navigation/native-stack'
  export const AnimatedHeaderHeightContext: Context<ReturnType<typeof useAnimatedHeaderHeight> | undefined>
}
