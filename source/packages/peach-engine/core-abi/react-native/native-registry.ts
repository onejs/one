import { observeDeviceMetrics } from '@one/runtime/native/style-viewport'
import { presentAppleAlert } from '@one/runtime/one/apple-alert.ios'
import { AppState as appleAppState } from '@one/runtime/one/apple-lifecycle.ios'
import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'
import { IOS_DYNAMIC_TYPE_SCALES } from '@peach/globals/dynamic-type-scales'
import RCTDeviceEventEmitter from 'react-native/Libraries/EventEmitter/RCTDeviceEventEmitter'
import manifest from 'react-native/package.json'

declare global {
  function __peachCall(op: 'appState'): 'active' | 'background'
}
const version = /^(\d+)\.(\d+)\.(\d+)(?:-(.+))?$/.exec(manifest.version)
if (!version) throw new Error('invalid installed React Native version')
const reactNativeVersion = {
  major: Number(version[1]),
  minor: Number(version[2]),
  patch: Number(version[3]),
  prerelease: version[4] ?? null,
}

function deviceInfo(metrics = __peachCall('deviceMetrics')) {
  const fontScale =
    metrics.fontScale ?? IOS_DYNAMIC_TYPE_SCALES[metrics.contentSizeCategory]
  if (fontScale === undefined) throw new Error('invalid native content size category')
  return {
    Dimensions: {
      window: { ...metrics.window, fontScale },
      screen: { ...metrics.screen, fontScale },
    },
    isIPhoneX_deprecated: metrics.isIPhoneX_deprecated,
  }
}

observeDeviceMetrics((metrics) => {
  globalThis.__peachCallJSModule('RCTDeviceEventEmitter', 'emit', [
    'didUpdateDimensions',
    deviceInfo(metrics).Dimensions,
  ])
})

const hostModules = {
  PlatformConstants: {
    getConstants: () => ({ ...__peachCall('platformConstants'), reactNativeVersion }),
  },
  SourceCode: {
    getConstants: () => ({ scriptURL: __peachCall('bundleURL') }),
  },
  ...(process.env.VXRN_PLATFORM === 'ios' && {
    DevMenu: {
      show: () => __peachCall('devMenu'),
      reload: () => __peachCall('reload'),
    },
    DevSettings: { reload: () => __peachCall('reload') },
  }),
  // an app without React Native links no native AppState; Apple's lifecycle answers it
  ...(process.env.VXRN_PLATFORM === 'ios' &&
    !Object.keys(globalThis.nativeModuleProxy).includes('AppState') && {
      AppState: {
        getConstants: () => ({ initialAppState: appleAppState.current() }),
        getCurrentAppState: (receive: (state: { app_state: string }) => void) =>
          receive({ app_state: appleAppState.current() }),
        addListener() {},
        removeListeners() {},
      },
    }),
  ...(process.env.VXRN_PLATFORM === 'ios' &&
    !Object.keys(globalThis.nativeModuleProxy).includes('AlertManager') && {
      AlertManager: {
        alertWithArgs(
          options: object,
          finish: (
            button: string,
            value?: string | { login: string; password: string },
          ) => void,
        ) {
          presentAppleAlert(options, (response) => finish(...response))
        },
      },
    }),
  ...(process.env.VXRN_PLATFORM === 'ios' &&
    !Object.keys(globalThis.nativeModuleProxy).includes('LinkingManager') && {
      LinkingManager: {
        getInitialURL: appleLinkingIOS.initialURL,
        openURL: appleLinkingIOS.open,
        openSettings: appleLinkingIOS.openSettings,
        // ios answers for the web and turns away a scheme the app has not declared
        async canOpenURL(url: string) {
          if (/^https?:/i.test(url)) return true
          throw new Error(
            `Unable to open URL: ${url}. Add ${url.split(':')[0]} to LSApplicationQueriesSchemes in your Info.plist.`,
          )
        },
        addListener() {},
        removeListeners() {},
      },
    }),
  ...(process.env.VXRN_PLATFORM === 'android' && {
    // react navigation asks for it on import; without its symbol view it falls back to images
    ReactNavigationMaterialSymbolModule: { isAvailable: () => false },
    AppState: {
      getConstants: () => ({ initialAppState: __peachCall('appState') }),
      getCurrentAppState: (
        receive: (state: { app_state: 'active' | 'background' }) => void,
      ) => receive({ app_state: __peachCall('appState') }),
    },
  }),
  ...((process.env.VXRN_PLATFORM === 'macos' ||
    process.env.VXRN_PLATFORM === 'linux') && {
    StatusBarManager: {
      getConstants: () => ({ HEIGHT: 0 }),
      getHeight: (receive: (size: { height: number }) => void) => receive({ height: 0 }),
      setHidden() {},
      setStyle() {},
      addListener() {},
      removeListeners() {},
    },
  }),
  DeviceInfo: { getConstants: deviceInfo },
}
if (Object.hasOwn(hostModules, 'AppState') && process.env.VXRN_PLATFORM === 'ios')
  appleAppState.subscribe((state) =>
    RCTDeviceEventEmitter.emit('appStateDidChange', { app_state: state }),
  )
if (Object.hasOwn(hostModules, 'LinkingManager'))
  appleLinkingIOS.subscribe((url) => RCTDeviceEventEmitter.emit('url', { url }))
const linkedModule = Reflect.get(globalThis, '__turboModuleProxy')
export const NativeModules = new Proxy(globalThis.nativeModuleProxy, {
  get(target, name) {
    if (Object.hasOwn(hostModules, name)) return Reflect.get(hostModules, name)
    const value = Reflect.get(target, name)
    return value ?? (typeof name === 'string' ? linkedModule?.(name) : undefined)
  },
  ownKeys: (target) => [
    ...new Set([...Reflect.ownKeys(target), ...Reflect.ownKeys(hostModules)]),
  ],
  getOwnPropertyDescriptor: (target, name) =>
    Object.hasOwn(hostModules, name)
      ? Reflect.getOwnPropertyDescriptor(hostModules, name)
      : Reflect.getOwnPropertyDescriptor(target, name),
})
export const TurboModuleRegistry = {
  get: (name: string) => Reflect.get(NativeModules, name) ?? null,
  getEnforcing(name: string) {
    const module: unknown = Reflect.get(NativeModules, name)
    if (module == null) throw new Error(`native module ${name} is not linked`)
    return module
  },
}
Reflect.set(globalThis, '__turboModuleProxy', TurboModuleRegistry.get)
