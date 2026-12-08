import { View, useWindowDimensions, type ViewProps } from 'react-native'
import { nativeViewProps, type WebViewProps } from '../platform/viewAttributes'
import {
  SafeAreaMetricsProvider,
  emptyMetrics,
  type SafeAreaViewOptions,
} from './safeArea'
import type {} from '@one/runtime/native/hostCallContract'

const { window } = __peachCall('deviceMetrics')
export const initialWindowMetrics = {
  insets: emptyMetrics.insets,
  frame: { x: 0, y: 0, width: window.width, height: window.height },
}

export function SafeAreaProvider({ children, style, ...props }: ViewProps) {
  const { width, height } = useWindowDimensions()
  return (
    <View {...props} style={[{ flex: 1 }, style]}>
      <SafeAreaMetricsProvider
        metrics={{ insets: emptyMetrics.insets, frame: { x: 0, y: 0, width, height } }}
      >
        {children}
      </SafeAreaMetricsProvider>
    </View>
  )
}

export function SafeAreaView({
  mode: _mode,
  edges: _edges,
  ...props
}: WebViewProps<ViewProps> & SafeAreaViewOptions) {
  return <View {...nativeViewProps(props)} />
}

export const SafeArea = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
