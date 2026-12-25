import { expect, test } from 'bun:test'
import { join } from 'node:path'
import { isReactNativeFlowSource } from './react-native-flow-source'

test('a react-native module is told by the host’s name for it as by its module path', () => {
  const pressability =
    '/app/node_modules/react-native/Libraries/Pressability/Pressability.js'
  expect(isReactNativeFlowSource(join(pressability))).toBe(true)
  expect(isReactNativeFlowSource(pressability)).toBe(true)
  expect(
    isReactNativeFlowSource(join('/app/node_modules/react-native/package.json')),
  ).toBe(false)
  expect(isReactNativeFlowSource(join('/app/node_modules/react/index.js'))).toBe(false)
})
