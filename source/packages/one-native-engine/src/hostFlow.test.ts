import { expect, test } from 'bun:test'
import { pathFunctions } from '@one/bundler/host-paths'
import { nativeFlowSource } from './hostFlow'

const { moduleId } = pathFunctions('win32')

// a module id as a POSIX host names it and as Bun's name on Windows comes in
const both = (...parts: string[]) => [
  ['', 'app', ...parts].join('/'),
  moduleId(['C:', 'app', ...parts].join('\\')),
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
