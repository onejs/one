import type { FileDirectories } from '../platform/file-system/contracts'
import type { OneSDKHandle } from '../platform/sdk/handle'
import type { OneSDKValue, SDKNative } from '../platform/sdk/wireContract'
import type { SecureStoreDriver } from '../platform/secure-store/nativeSecureStore'
import type { SecureStoreOptions } from '../platform/secure-store/types'
import type { OneAdaptive } from '../platform/specs/OneAdaptive.nitro'
import type { OneFileSystem } from '../platform/specs/OneFileSystem.nitro'
import type { OneHaptics } from '../platform/specs/OneHaptics.nitro'
import type { OneNetwork } from '../platform/specs/OneNetwork.nitro'
import type { OneNotifications } from '../platform/specs/OneNotifications.nitro'
import type { OneScreenCapture } from '../platform/specs/OneScreenCapture.nitro'
import type { OneSecureStore } from '../platform/specs/OneSecureStore.nitro'
import type { OneUpdates } from '../platform/specs/OneUpdates.nitro'
import type { TestEvent } from './types'
import type { PeachDevice, StorageHost } from '@one/runtime/web/coreContract'

function handle(typeName: string): OneSDKHandle {
  return {
    typeName,
    name: typeName,
    toString: () => typeName,
    equals: (other) => other.name === typeName,
    dispose() {},
  }
}

export function headlessIOSServices(
  storage: StorageHost,
  device: PeachDevice,
  events: TestEvent[],
) {
  const defaults = handle('NSUserDefaults')
  const bundle = handle('NSBundle')
  const preferences = new Map<string, boolean | number | string>()
  for (let index = 0; index < storage.length(); index++) {
    const key = storage.key(index)
    if (key !== null) {
      const value = storage.get(key)
      if (value !== null) preferences.set(key, value)
    }
  }

  function sdkCall(
    module: string,
    id: number,
    receiver?: OneSDKValue,
    arg?: OneSDKValue,
    value?: OneSDKValue,
  ): OneSDKValue {
    // the generated Foundation facade uses stable member IDs for these host services.
    if (module === 'Foundation' || /^Foundation_[0-9a-f]+$/.test(module)) {
      if (id === 0xa1320697987f1) return defaults
      if (id === 0xd25cd4a82a3b3) return bundle
      if (receiver === bundle && id === 0xb45ecd3a0b0af) return null
      if (receiver === defaults) {
        if (id === 0x439617b2157f9 && typeof value === 'string') {
          if (
            typeof arg === 'string' ||
            typeof arg === 'boolean' ||
            typeof arg === 'number'
          )
            preferences.set(value, arg)
          else
            throw new Error('Headless iOS defaults require a string, number or boolean')
          return null
        }
        if (typeof arg === 'string') {
          const stored = preferences.get(arg)
          if (id === 0xf88cb591b5dff)
            return stored === true || stored === 'true' || Number(stored) === 1
          if (id === 0x9787885e6edc4) return stored ?? null
          if (id === 0xcdf657158d37) return stored === undefined ? null : String(stored)
          if (id === 0xe52b6eaf4defa) {
            preferences.delete(arg)
            return null
          }
        }
      }
    }
    throw new Error(`Unsupported headless iOS SDK operation: ${module} ${id}`)
  }

  const sdk: SDKNative = {
    call: sdkCall,
    callSync(module, id, data) {
      return sdkCall(module, id, data)
    },
    async callAsync(module, id, receiver, arg, value) {
      return sdkCall(module, id, receiver, arg, value)
    },
    async callFunction() {
      throw new Error('Headless iOS does not support SDK callbacks')
    },
    observe() {
      throw new Error('Headless iOS does not support SDK observations')
    },
    subscribe() {
      throw new Error('Headless iOS does not support SDK subscriptions')
    },
  }

  const directories: FileDirectories = {
    documents: 'file:///Documents/',
    cache: 'file:///Library/Caches/',
    applicationSupport: 'file:///Library/Application%20Support/',
    temporary: 'file:///tmp/',
  }
  const folders = new Set(
    Object.values(directories).map((path) => path.replace(/\/$/, '')),
  )
  const files = new Map<string, string>()
  const writeText: OneFileSystem['writeText'] = (uri, text, encoding, append) => {
    const content =
      encoding === 'base64' ? Buffer.from(text, 'base64').toString('utf8') : text
    files.set(uri, append ? (files.get(uri) ?? '') + content : content)
  }
  const fileSystem = {
    name: 'OneFileSystem',
    getDirectories: () => directories,
    getBundleDirectory: () => 'file:///Bundle/',
    pathInfo(uri: string) {
      const directory = folders.has(uri.replace(/\/$/, ''))
      return { exists: directory || files.has(uri), isDirectory: directory }
    },
    fileExists: (uri: string) => files.has(uri),
    createDirectoryEntry: (uri: string) => void folders.add(uri.replace(/\/$/, '')),
    readText(uri: string) {
      const content = files.get(uri)
      if (content === undefined) throw new Error(`No file at ${uri}`)
      return content
    },
    readTextAsync: async (uri: string) => fileSystem.readText(uri),
    writeText,
    writeTextAsync: async (...args: Parameters<typeof writeText>) => writeText(...args),
    deleteEntry(uri: string) {
      files.delete(uri)
      folders.delete(uri.replace(/\/$/, ''))
    },
  }
  const screenCapture: Pick<OneScreenCapture, 'name' | 'getState' | 'addStateListener'> =
    {
      name: 'OneScreenCapture',
      async getState() {
        return 'inactive'
      },
      addStateListener() {
        return () => {}
      },
    }
  const online: Awaited<ReturnType<OneNetwork['getState']>> = {
    type: 'wifi',
    isConnected: true,
    isInternetReachable: true,
  }
  let networkListeners = 0
  const network: Pick<OneNetwork, 'name' | 'getState' | 'addStateListener'> = {
    name: 'OneNetwork',
    getState: async () => online,
    addStateListener(listener) {
      let active = true
      // the monitor sends its state once, when the first listener starts it
      if (networkListeners++ === 0) queueMicrotask(() => active && listener(online))
      return () => {
        if (active) networkListeners--
        active = false
      }
    },
  }
  const notifications: Pick<
    OneNotifications,
    'name' | 'setListeners' | 'getPendingNotificationResponses'
  > = {
    name: 'OneNotifications',
    setListeners() {},
    getPendingNotificationResponses: () => [],
  }
  const updates: Pick<
    OneUpdates,
    'name' | 'isEnabled' | 'isEmbeddedLaunch' | 'markLaunchSuccessful'
  > = {
    name: 'OneUpdates',
    isEnabled: false,
    isEmbeddedLaunch: true,
    markLaunchSuccessful() {},
  }
  const sizeClass: ReturnType<OneAdaptive['getInitialSizeClass']> = {
    horizontal: 'compact',
    vertical: device.width > device.height ? 'compact' : 'regular',
  }
  const adaptive: Pick<
    OneAdaptive,
    | 'name'
    | 'getInitialSizeClass'
    | 'getInitialHinge'
    | 'getSizeClass'
    | 'getHinge'
    | 'addSizeClassListener'
    | 'addHingeListener'
  > = {
    name: 'OneAdaptive',
    getInitialSizeClass: () => sizeClass,
    getInitialHinge: () => undefined,
    getSizeClass: async () => sizeClass,
    getHinge: async () => undefined,
    addSizeClassListener: () => () => {},
    addHingeListener: () => () => {},
  }
  const haptics: Pick<
    OneHaptics,
    'name' | 'selection' | 'impact' | 'notification' | 'performAndroidHaptics'
  > = {
    name: 'OneHaptics',
    selection: () => void events.push({ type: 'haptic', kind: 'selection' }),
    impact: () => void events.push({ type: 'haptic', kind: 'impact' }),
    notification: () => void events.push({ type: 'haptic', kind: 'notification' }),
    performAndroidHaptics() {},
  }

  const secrets = new Map<string, string>()
  const secret = (key: string, options: SecureStoreOptions) => {
    if (options.requireAuthentication || options.accessGroup !== undefined)
      throw new Error(
        'Headless iOS SecureStore has no authentication or access groups. Test those on a device',
      )
    return JSON.stringify([options.keychainService ?? '', key])
  }
  const secureStore: SecureStoreDriver & Pick<OneSecureStore, 'name'> = {
    name: 'OneSecureStore',
    getItemSync: (key, options) => secrets.get(secret(key, options)),
    setItemSync: (key, value, options) => void secrets.set(secret(key, options), value),
    deleteItemSync: (key, options) => void secrets.delete(secret(key, options)),
    getItem: async (key, options) => secureStore.getItemSync(key, options),
    setItem: async (key, value, options) => secureStore.setItemSync(key, value, options),
    deleteItem: async (key, options) => secureStore.deleteItemSync(key, options),
  }

  return {
    createHybridObject(name: string) {
      if (name === 'OneSecureStore') return secureStore
      if (name === 'OneSDK') return sdk
      if (name === 'OneFileSystem') return fileSystem
      if (name === 'OneScreenCapture') return screenCapture
      if (name === 'OneNetwork') return network
      if (name === 'OneNotifications') return notifications
      if (name === 'OneUpdates') return updates
      if (name === 'OneAdaptive') return adaptive
      if (name === 'OneHaptics') return haptics
      if (name === 'OneStorage') {
        return {
          getItem: storage.get,
          setItem: storage.set,
          removeItem: storage.remove,
          getAllKeys: () =>
            Array.from({ length: storage.length() }, (_, index) =>
              storage.key(index),
            ).filter((key) => key !== null),
        }
      }
      throw new Error(`Unsupported headless iOS service: ${name}`)
    },
  }
}
