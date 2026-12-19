import { expect, test } from 'bun:test'
import {
  pressabilityTimerImports,
  resolvePressabilityNativeSeam,
} from './pressability-native-seams'

const pressability = 'node_modules/react-native/Libraries/Pressability/Pressability.js'

test('a Windows importer inside react-native takes its native seams as a POSIX one does', () => {
  for (const importer of [
    'C:\\app\\' + pressability.replaceAll('/', '\\'),
    '/app/' + pressability,
  ]) {
    expect(resolvePressabilityNativeSeam('../Utilities/Platform', importer)).toBe(
      "export { Platform as default } from '@peach/compat/rn-upstream-seams';",
    )
    expect(resolvePressabilityNativeSeam('./PressabilityDebug', importer)).toBeNull()
  }
})

test('an importer outside react-native keeps its own imports on every host', () => {
  expect(
    resolvePressabilityNativeSeam('../Utilities/Platform', 'C:\\app\\src\\App.js'),
  ).toBeNull()
  expect(
    resolvePressabilityNativeSeam('../Utilities/Platform', '/app/src/App.js'),
  ).toBeNull()
  expect(
    resolvePressabilityNativeSeam(
      'react',
      'C:\\app\\' + pressability.replaceAll('/', '\\'),
    ),
  ).toBeNull()
})

test('Pressability takes the seam timers whichever separator its module id holds', () => {
  const timers =
    "import { setTimeout, clearTimeout } from '@peach/compat/rn-upstream-seams';\n"
  expect(pressabilityTimerImports('C:\\app\\' + pressability.replaceAll('/', '\\'))).toBe(
    timers,
  )
  expect(pressabilityTimerImports('/app/' + pressability + '?raw')).toBe(timers)
  expect(pressabilityTimerImports('C:\\app\\src\\Pressability.js')).toBe('')
})
