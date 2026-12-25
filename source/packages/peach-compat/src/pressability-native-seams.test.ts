import { expect, test } from 'bun:test'
import { join } from 'node:path'
import {
  pressabilityTimerImports,
  resolvePressabilityNativeSeam,
} from './pressability-native-seams'

const pressability =
  '/app/node_modules/react-native/Libraries/Pressability/Pressability.js'
const hostPressability = join(pressability)

test('an importer inside react-native takes its native seams by the host’s name as by its module path', () => {
  for (const importer of [hostPressability, pressability]) {
    expect(resolvePressabilityNativeSeam('../Utilities/Platform', importer)).toBe(
      "export { Platform as default } from '@peach/compat/rn-upstream-seams';",
    )
    expect(resolvePressabilityNativeSeam('./PressabilityDebug', importer)).toBeNull()
  }
})

test('an importer outside react-native keeps its own imports on every host', () => {
  expect(
    resolvePressabilityNativeSeam('../Utilities/Platform', join('/app/src/App.js')),
  ).toBeNull()
  expect(
    resolvePressabilityNativeSeam('../Utilities/Platform', '/app/src/App.js'),
  ).toBeNull()
  expect(resolvePressabilityNativeSeam('react', hostPressability)).toBeNull()
})

test('Pressability takes the seam timers by the host’s name as by its module path', () => {
  const timers =
    "import { setTimeout, clearTimeout } from '@peach/compat/rn-upstream-seams';\n"
  expect(pressabilityTimerImports(hostPressability)).toBe(timers)
  expect(pressabilityTimerImports(pressability + '?raw')).toBe(timers)
  expect(pressabilityTimerImports(join('/app/src/Pressability.js'))).toBe('')
})
