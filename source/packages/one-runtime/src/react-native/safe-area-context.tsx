export * from 'react-native-safe-area-context/src/SafeAreaContext'
export { SafeAreaView } from 'react-native-safe-area-context/src/SafeAreaView.web'
export type * from 'react-native-safe-area-context/src/SafeArea.types'

const metrics = __peachCall('deviceMetrics')
export const initialWindowMetrics = {
  insets: metrics.safeArea,
  frame: { x: 0, y: 0, width: metrics.window.width, height: metrics.window.height },
}
export const initialWindowSafeAreaInsets = initialWindowMetrics.insets
