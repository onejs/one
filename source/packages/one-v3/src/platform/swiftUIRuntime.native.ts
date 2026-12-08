import {
  Image,
  NativeModules,
  Platform,
  PlatformColor,
  ScrollView,
  StyleSheet,
  Text,
  TextInput,
  View,
  processColor,
} from 'react-native'
import { systemColorRole } from './color/systemColor.ios'

export function processSwiftColor(value: Parameters<typeof processColor>[0]) {
  const role = Platform.OS === 'ios' ? systemColorRole(value) : undefined
  return processColor(role === undefined ? value : PlatformColor(role))
}

export const flattenSwiftStyle = StyleSheet.flatten

export function swiftSystemVersion() {
  return Number.parseFloat(String(Platform.Version))
}

export function swiftAsyncActionModule(): unknown {
  return NativeModules.OneNativeAsyncActionModule
}

const nativeChildren = new Set<unknown>(
  [View, Text, Image, ScrollView, TextInput].filter(Boolean),
)

export function isReactNativeChild(type: unknown) {
  return nativeChildren.has(type)
}
