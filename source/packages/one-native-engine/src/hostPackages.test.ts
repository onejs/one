import { expect, test } from 'bun:test'
import { join } from 'node:path'
import { resolveMotionImport } from './hostPackages'

const adapters = join(import.meta.dirname, '../../one-runtime/src/react-native')

test('Reanimated and Gesture Handler take One’s adapters from a Windows importer as from a POSIX one', () => {
  for (const separator of ['/', '\\']) {
    const installed = (...parts: string[]) =>
      ['', 'app', 'node_modules', ...parts].join(separator)
    expect(
      resolveMotionImport(
        './core',
        installed('react-native-reanimated', 'src', 'WorkletEventHandler.native.ts'),
      ),
    ).toBe(join(adapters, 'reanimated-events.ts'))
    expect(
      resolveMotionImport(
        '../../v3/detectors',
        installed(
          'react-native-gesture-handler',
          'src',
          'v3',
          'components',
          'GestureDetector.tsx',
        ),
      ),
    ).toBe(join(adapters, 'gesture-handler-v3.ts'))
    expect(
      resolveMotionImport('./core', installed('react-native-svg', 'src', 'index.ts')),
    ).toBeUndefined()
  }
})
