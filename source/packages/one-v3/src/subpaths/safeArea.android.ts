import { initialWindowMetrics, SafeAreaProvider } from '../router/safeAreaRoot.native'
import { SafeAreaView } from '../router/safeAreaWeb'

export const SafeArea = Object.freeze({
  Provider: SafeAreaProvider,
  View: SafeAreaView,
  initialMetrics: initialWindowMetrics,
})
