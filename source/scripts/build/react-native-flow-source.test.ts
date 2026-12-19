import { expect, test } from 'bun:test'
import { isReactNativeFlowSource } from './react-native-flow-source'

test('a react-native module is told by its path on Windows as on POSIX', () => {
  expect(
    isReactNativeFlowSource(
      'C:\\app\\node_modules\\react-native\\Libraries\\Pressability\\Pressability.js',
    ),
  ).toBe(true)
  expect(
    isReactNativeFlowSource(
      '/app/node_modules/react-native/Libraries/Pressability/Pressability.js',
    ),
  ).toBe(true)
  expect(
    isReactNativeFlowSource('C:\\app\\node_modules\\react-native\\package.json'),
  ).toBe(false)
  expect(isReactNativeFlowSource('C:\\app\\node_modules\\react\\index.js')).toBe(false)
})
