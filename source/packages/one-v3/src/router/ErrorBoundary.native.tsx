import { Pressable, ScrollView, StyleSheet, Text, View } from 'react-native'
import { SafeAreaView } from './safeAreaNative.native'
import type { ErrorBoundaryProps } from './routeModules'

export function ErrorBoundary({ error, retry, route }: ErrorBoundaryProps) {
  const development = process.env.NODE_ENV === 'development'
  return (
    <SafeAreaView style={styles.screen}>
      <View style={styles.panel}>
        <Text accessibilityRole="header" style={styles.title}>
          Something went wrong
        </Text>
        {route?.routeName && (
          <Text style={styles.detail}>on route: {route.routeName}</Text>
        )}
        <Text accessibilityRole="alert" style={styles.message}>
          {error.message || 'An unexpected error occurred'}
        </Text>
        {development && error.stack && (
          <ScrollView style={styles.diagnostics}>
            <Text style={styles.detail}>{error.stack}</Text>
          </ScrollView>
        )}
        <Pressable
          accessibilityRole="button"
          onPress={() => void retry()}
          style={styles.button}
        >
          <Text style={styles.buttonLabel}>Try Again</Text>
        </Pressable>
      </View>
    </SafeAreaView>
  )
}

const styles = StyleSheet.create({
  screen: {
    flex: 1,
    backgroundColor: '#0a0a0f',
  },
  panel: {
    flex: 1,
    justifyContent: 'center',
    padding: 24,
    gap: 16,
  },
  title: {
    color: '#e8e8e8',
    fontSize: 22,
    fontWeight: '600',
    textAlign: 'center',
  },
  message: {
    color: '#f87171',
    backgroundColor: '#1a1a2e',
    padding: 16,
    borderRadius: 8,
  },
  detail: { color: '#a0a0a0' },
  diagnostics: { maxHeight: 200, flexGrow: 0 },
  button: { padding: 12, borderRadius: 8, backgroundColor: '#3b82f6' },
  buttonLabel: { color: 'white', textAlign: 'center', fontWeight: '500' },
})
