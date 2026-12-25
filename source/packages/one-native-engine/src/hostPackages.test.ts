import { expect, test } from 'bun:test'
import { join, pathFunctions } from '@one/bundler/host-paths'
import { resolveMotionImport } from './hostPackages'

const adapters = join(import.meta.dirname, '../../one-runtime/src/react-native')
const { moduleId } = pathFunctions('win32')

test('Reanimated and Gesture Handler take One’s adapters from a Windows importer as from a POSIX one', () => {
  for (const root of ['/app/', 'C:\\app\\']) {
    const installed = (path: string) =>
      moduleId(root + (root.startsWith('/') ? path : path.replaceAll('/', '\\')))
    expect(
      resolveMotionImport(
        './core',
        installed(
          'node_modules/react-native-reanimated/src/WorkletEventHandler.native.ts',
        ),
      ),
    ).toBe(join(adapters, 'reanimated-events.ts'))
    expect(
      resolveMotionImport(
        '../../v3/detectors',
        installed(
          'node_modules/react-native-gesture-handler/src/v3/components/GestureDetector.tsx',
        ),
      ),
    ).toBe(join(adapters, 'gesture-handler-v3.ts'))
    expect(
      resolveMotionImport(
        './core',
        installed('node_modules/react-native-svg/src/index.ts'),
      ),
    ).toBeUndefined()
  }
})
