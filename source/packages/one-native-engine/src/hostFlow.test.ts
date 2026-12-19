import { expect, test } from 'bun:test'
import { nativeFlowSource } from './hostFlow'

// each path as a POSIX host and a Windows host name it
const both = (...parts: string[]) => [
  ['', 'app', ...parts].join('/'),
  ['C:', 'app', ...parts].join('\\'),
]

test('React Native’s Flow sources are stripped on Windows as on Linux and macOS', () => {
  for (const path of [
    ...both(
      'node_modules',
      'react-native',
      'Libraries',
      'EventEmitter',
      'NativeEventEmitter.js',
    ),
    ...both('node_modules', '@react-native', 'js-polyfills', 'error-guard.js'),
    ...both(
      'node_modules',
      '@react-native',
      'virtualized-lists',
      'Lists',
      'VirtualizedList.js',
    ),
  ])
    expect(nativeFlowSource.test(path)).toBe(true)
  for (const path of [
    ...both('node_modules', 'react-native-svg', 'lib', 'module', 'index.js'),
    ...both('node_modules', '@react-native', 'assets-registry', 'registry.js'),
    ...both('node_modules', 'react-native', 'types', 'index.d.ts'),
    ...both('src', 'react-native', 'App.js'),
  ])
    expect(nativeFlowSource.test(path)).toBe(false)
})
