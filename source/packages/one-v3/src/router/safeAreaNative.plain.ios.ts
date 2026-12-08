import { initialWindowMetrics, SafeAreaProvider } from './safeAreaRoot.native'
import { SafeAreaView } from './safeAreaWeb'

export { initialWindowMetrics, SafeAreaProvider, SafeAreaView }
export * from './safeArea'

export const SafeArea = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
