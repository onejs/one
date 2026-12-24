import { dirname, join, resolve, sep } from 'node:path'
import onePackage from '../../one-v3/package.json'
import { posixSeparators } from '@one/host-paths'

export const animatedHeaderImport =
  /(^|\/)useAnimatedHeaderHeight(?:\.js)?$|^@react-navigation\/native-stack\/animated-header-context$/

export function resolveReactNativeManifest(require: NodeJS.Require) {
  try {
    return require.resolve('react-native/package.json')
  } catch (error) {
    if (error instanceof Error && 'code' in error && error.code === 'MODULE_NOT_FOUND')
      return undefined
    throw error
  }
}

export function animatedHeaderContext(require: NodeJS.Require) {
  return join(
    dirname(require.resolve('@react-navigation/native-stack/package.json')),
    'lib/module/utils/useAnimatedHeaderHeight.js',
  )
}

const runtimePackages = new Map([
  ['one/code', join('../../one-v3', onePackage.exports['./code']['react-native'])],
  ['one/ui', join('../../one-v3', onePackage.exports['./ui']['react-native'])],
  ['one/keyboard', '../../one-v3/src/keyboard/index.native.ts'],
  ['one/skin', join('../../one-v3', onePackage.exports['./skin'])],
  [
    'react-native-keyboard-controller',
    '../../one-v3/src/keyboard/reactNativeCompatibility.native.ts',
  ],
  ['react-native-svg', '../../one-runtime/src/vector/svg.tsx'],
])

const adapters = join(import.meta.dirname, '../../one-runtime/src/react-native')
const reactNativeLibraries = new Map([
  ['react-native-gesture-handler', 'gesture-handler-v3.ts'],
  ['react-native-reanimated', 'reanimated.tsx'],
  ['react-native-worklets', 'reanimated-worklets.ts'],
  ['react-native-safe-area-context', 'safe-area-context.tsx'],
])
const framework = resolve(import.meta.dirname, '../..') + sep

// react native libraries One implements or compiles itself; an app's other native
// libraries compile from their own podspecs
export const oneReactNativeLibraries = new Set([
  '@op-engineering/op-sqlite',
  ...[...runtimePackages.keys()].filter((name) => name.startsWith('react-native-')),
  ...reactNativeLibraries.keys(),
  'react-native-screens',
])
const gestureImports = new Map([
  ['../../v3/detectors', 'gesture-handler-v3.ts'],
  ['../../v3/hooks/gestures', 'gesture-handler-v3.ts'],
  ['../../v3/hooks/utils/reanimatedUtils', 'gesture-handler-values.ts'],
  ['../../handlers/gestures/reanimatedWrapper', 'gesture-handler-reanimated.ts'],
])

export function resolveMotionImport(specifier: string, importer: string) {
  const importerPath = posixSeparators(importer)
  if (importerPath.includes('/react-native-reanimated/src/')) {
    if (
      specifier === '../../animation' &&
      importerPath.includes('/layoutReanimation/animationBuilder/')
    )
      return join(adapters, 'reanimated-animation.ts')
    if (
      specifier === './useSharedValue' &&
      importerPath.endsWith('/hook/useScrollOffset.native.ts')
    )
      return join(adapters, 'reanimated-value.ts')
    if (specifier === './core' && importerPath.endsWith('/WorkletEventHandler.native.ts'))
      return join(adapters, 'reanimated-events.ts')
    if (specifier.endsWith('/WorkletEventHandler'))
      return resolve(dirname(importer), `${specifier}.native.ts`)
  }
  if (importerPath.includes('/react-native-gesture-handler/')) {
    const adapter = gestureImports.get(specifier)
    if (adapter) return join(adapters, adapter)
  }
}

export function resolveHostPackage(specifier: string, importer: string, plain: boolean) {
  const target = runtimePackages.get(specifier)
  if (target) return join(import.meta.dirname, target)
  // releases ship no react native adapters: a plain app's own imports resolve from
  // node_modules, where the bundle check names the react native module
  const adapter = reactNativeLibraries.get(specifier)
  if (adapter && (!plain || importer.startsWith(framework)))
    return join(adapters, adapter)
}
