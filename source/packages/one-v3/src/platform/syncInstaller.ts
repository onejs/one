import { createMemorySyncFactory } from './syncMemoryHost'

// base installer: runtimes without the OneNative TurboModule (web, node)
// install the in-memory host. Metro resolves syncInstaller.native for iOS
// and Android, where a missing module still throws (see getNativeSyncFactory).
type SyncStateInstaller = {
  install(): boolean
}

export function getSyncStateInstaller(): SyncStateInstaller | null {
  return {
    install: () => {
      if (Reflect.get(globalThis, '__OneNativeSyncState') === undefined)
        Reflect.set(globalThis, '__OneNativeSyncState', createMemorySyncFactory())
      return true
    },
  }
}
