import { TurboModuleRegistry } from 'react-native'
import type { Spec as SyncStateSpec } from './specs/OneNativeSyncStateNativeModule.native'

// Metro resolves this module for iOS and Android only; the base module stays
// web-safe. the spec import is type-only, so the codegen input never bundles.
//
// the installer stages the worklets UI holder global first (the reanimated
// pattern): Android reads it to reach the UI runtime for the JSI install, and
// iOS ignores it. initialize worklets when installing the first sync state.
// worklets is an optional peer; without it Android's install reports that it
// needs the UI runtime.
export function getSyncStateInstaller(): Pick<SyncStateSpec, 'install'> | null {
  const module = TurboModuleRegistry.get<SyncStateSpec>('OneNativeSyncState')
  if (!module) return null
  return {
    install: () => {
      let worklets: typeof import('react-native-worklets')
      try {
        worklets = require('react-native-worklets')
      } catch {
        return module.install()
      }
      Reflect.set(
        globalThis,
        '__UI_WORKLET_RUNTIME_HOLDER',
        worklets.getUIRuntimeHolder(),
      )
      try {
        return module.install()
      } finally {
        Reflect.deleteProperty(globalThis, '__UI_WORKLET_RUNTIME_HOLDER')
      }
    },
  }
}
