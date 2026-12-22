// canonical compat stub resolution data.
//
// this file owns package specifiers and stub source files for stubs that are
// resolved by build tools. runtime wiring in stub-registry.ts should reference
// these entries instead of repeating string keys.

export type CompatStubRuntimeTier = 'core' | 'lazy' | 'none'
export type CompatStubBuildResolver = 'vite' | 'dep-prebundle'

export type CompatPackageStubEntry = {
  specifier: string
  stubFile: string
  runtimeTier: CompatStubRuntimeTier
  buildResolvers: readonly CompatStubBuildResolver[]
}

export type CompatPublishedBrowserEntry = {
  specifier: string
}

export const COMPAT_REACT_NATIVE_DEEP_STUBS = {
  platform: {
    specifier: 'react-native/Libraries/Utilities/Platform',
    stubFile: 'rn-libraries/PressabilityPlatform.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  batchedBridge: {
    specifier: 'react-native/Libraries/BatchedBridge/BatchedBridge',
    stubFile: 'rn-libraries/BatchedBridge.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeModules: {
    specifier: 'react-native/Libraries/BatchedBridge/NativeModules',
    stubFile: 'rn-libraries/NativeModules.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  assetRegistry: {
    specifier: 'react-native/asset-registry',
    stubFile: 'rn-libraries/AssetRegistry.ts',
    runtimeTier: 'core',
    buildResolvers: ['dep-prebundle'],
  },
  // react native 0.87 absorbed this package into react-native. packages built
  // against older releases still import the identical legacy entry.
  assetRegistryLegacy: {
    specifier: '@react-native/assets-registry/registry',
    stubFile: 'rn-libraries/AssetRegistry.ts',
    runtimeTier: 'core',
    buildResolvers: ['dep-prebundle'],
  },
  // expo 58's keyboard interop deep-imports TextInputState, whose flow source
  // does not parse outside metro. preserve its focus bookkeeping in the stub.
  textInputState: {
    specifier: 'react-native/Libraries/Components/TextInput/TextInputState',
    stubFile: 'rn-libraries/TextInputState.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  usePressability: {
    specifier: 'react-native/Libraries/Pressability/usePressability',
    stubFile: 'rn-libraries/usePressability.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeEventEmitter: {
    specifier: 'react-native/Libraries/EventEmitter/NativeEventEmitter',
    stubFile: 'rn-libraries/NativeEventEmitter.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  vendorEventEmitter: {
    specifier: 'react-native/Libraries/vendor/emitter/EventEmitter',
    stubFile: 'rn-libraries/EventEmitter.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  rctNetworking: {
    specifier: 'react-native/Libraries/Network/RCTNetworking',
    stubFile: 'rn-libraries/RCTNetworking.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  rctDeviceEventEmitter: {
    specifier: 'react-native/Libraries/EventEmitter/RCTDeviceEventEmitter',
    stubFile: 'rn-libraries/RCTDeviceEventEmitter.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  pressability: {
    specifier: 'react-native/Libraries/Pressability/Pressability',
    stubFile: 'rn-libraries/Pressability.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  pressabilityDebug: {
    specifier: 'react-native/Libraries/Pressability/PressabilityDebug',
    stubFile: 'rn-libraries/PressabilityDebug.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  reactFabric: {
    specifier: 'react-native/Libraries/Renderer/shims/ReactFabric',
    stubFile: 'rn-libraries/ReactFabric.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  reactFabricPublicInstance: {
    specifier:
      'react-native/Libraries/ReactNative/ReactFabricPublicInstance/ReactFabricPublicInstance',
    stubFile: 'rn-libraries/ReactFabricPublicInstance.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  reactNativeRenderer: {
    specifier: 'react-native/Libraries/Renderer/shims/ReactNative',
    stubFile: 'rn-libraries/ReactNative.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  reactNativeViewConfigRegistry: {
    specifier: 'react-native/Libraries/Renderer/shims/ReactNativeViewConfigRegistry',
    stubFile: 'rn-libraries/ReactNativeViewConfigRegistry.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  appContainer: {
    specifier: 'react-native/Libraries/ReactNative/AppContainer',
    stubFile: 'rn-libraries/AppContainer.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  appRegistry: {
    specifier: 'react-native/Libraries/ReactNative/AppRegistry',
    stubFile: 'rn-libraries/AppRegistry.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  registerCallableModule: {
    specifier: 'react-native/Libraries/Core/registerCallableModule',
    stubFile: 'rn-libraries/registerCallableModule.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  rendererImplementation: {
    specifier: 'react-native/Libraries/ReactNative/RendererImplementation',
    stubFile: 'rn-libraries/RendererImplementation.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  rendererProxy: {
    specifier: 'react-native/Libraries/ReactNative/RendererProxy',
    stubFile: 'rn-libraries/RendererProxy.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  getDevServer: {
    specifier: 'react-native/Libraries/Core/Devtools/getDevServer',
    stubFile: 'rn-libraries/getDevServer.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  codegenNativeCommands: {
    specifier: 'react-native/Libraries/Utilities/codegenNativeCommands',
    stubFile: 'rn-libraries/codegenNativeCommands.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  codegenNativeComponent: {
    specifier: 'react-native/Libraries/Utilities/codegenNativeComponent',
    stubFile: 'rn-libraries/codegenNativeComponent.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  viewNativeComponent: {
    specifier: 'react-native/Libraries/Components/View/ViewNativeComponent',
    stubFile: 'rn-libraries/ViewNativeComponent.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  textNativeComponent: {
    specifier: 'react-native/Libraries/Text/TextNativeComponent',
    stubFile: 'rn-libraries/TextNativeComponent.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  requireNativeComponent: {
    specifier: 'react-native/Libraries/ReactNative/requireNativeComponent',
    stubFile: 'rn-libraries/codegenNativeComponent.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  assetSourceResolver: {
    specifier: 'react-native/Libraries/Image/AssetSourceResolver',
    stubFile: 'rn-libraries/AssetSourceResolver.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  resolveAssetSource: {
    specifier: 'react-native/Libraries/Image/resolveAssetSource',
    stubFile: 'rn-libraries/resolveAssetSource.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  viewConfigIgnore: {
    specifier: 'react-native/Libraries/NativeComponent/ViewConfigIgnore',
    stubFile: 'rn-libraries/ViewConfigIgnore.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeComponentRegistry: {
    specifier: 'react-native/Libraries/NativeComponent/NativeComponentRegistry',
    stubFile: 'rn-libraries/NativeComponentRegistry.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  // RN TurboModule spec for SourceCode. third-party libraries import
  // this directly to read `scriptURL`; without the deep-path stub the
  // resolver returns the react-native shim's namespace object (no
  // `getConstants`) and uniswap/artsy crash on boot.
  nativeSourceCode: {
    specifier: 'react-native/src/private/specs/modules/NativeSourceCode',
    stubFile: 'rn-libraries/NativeSourceCode.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeSourceCodeDeprecated: {
    specifier: 'react-native/src/private/specs_DEPRECATED/modules/NativeSourceCode',
    stubFile: 'rn-libraries/NativeSourceCode.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeSourceCodeLibraries: {
    specifier: 'react-native/Libraries/NativeModules/specs/NativeSourceCode',
    stubFile: 'rn-libraries/NativeSourceCode.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  // RN TurboModule spec for the Android StatusBar. libraries import it
  // directly and `Object.assign` over its default export; the shim namespace
  // the resolver would otherwise return has a getter-only `default`.
  nativeStatusBarManagerAndroid: {
    specifier:
      'react-native/Libraries/Components/StatusBar/NativeStatusBarManagerAndroid',
    stubFile: 'rn-libraries/NativeStatusBarManagerAndroid.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
  nativeStatusBarManagerAndroidDeprecated: {
    specifier:
      'react-native/src/private/specs_DEPRECATED/modules/NativeStatusBarManagerAndroid',
    stubFile: 'rn-libraries/NativeStatusBarManagerAndroid.ts',
    runtimeTier: 'core',
    buildResolvers: ['vite', 'dep-prebundle'],
  },
} as const satisfies Record<string, CompatPackageStubEntry>

export {
  SOOTSIM_COMPAT_WRAPPER_REAL_PACKAGES,
  PEACH_REACT_NATIVE_UPSTREAM_MODULES,
  PEACH_UPSTREAM_MODULES,
} from './wrapper-real-packages.ts'
export type { CompatWrapperRealPackageEntry } from './wrapper-real-packages.ts'

// packages in this list publish a supported browser entry, but SootSim's
// Metro-compatible resolver correctly prefers their `react-native` export for
// every other package. resolve only these reviewed exceptions to the upstream
// browser artifact instead of copying that implementation into a compat stub.
// relative imports under that artifact also use the package's `.web.*` sibling
// before the normal `.ios.*` / `.native.*` order.
export const SOOTSIM_COMPAT_PUBLISHED_BROWSER_ENTRIES = {
  reactNativeNitroFetch: {
    specifier: 'react-native-nitro-fetch',
  },
} as const satisfies Record<string, CompatPublishedBrowserEntry>

export type CompatReactNativeDeepStubKey = keyof typeof COMPAT_REACT_NATIVE_DEEP_STUBS

function hasBuildResolver(
  entry: CompatPackageStubEntry,
  resolver: CompatStubBuildResolver,
): boolean {
  return entry.buildResolvers.includes(resolver)
}

export function reactNativeDeepStubsForBuildResolver(
  resolver: CompatStubBuildResolver,
): CompatPackageStubEntry[] {
  return (
    Object.values(COMPAT_REACT_NATIVE_DEEP_STUBS) as CompatPackageStubEntry[]
  ).filter((entry) => hasBuildResolver(entry, resolver))
}

export function reactNativeDeepStubSpecifiersByRuntimeTier(
  tier: Exclude<CompatStubRuntimeTier, 'none'>,
): string[] {
  return Object.values(COMPAT_REACT_NATIVE_DEEP_STUBS)
    .filter((entry) => entry.runtimeTier === tier)
    .map((entry) => entry.specifier)
}

export function reactNativeDeepImportSpecifier(source: string): string | undefined {
  const match =
    /(?:^|\/)(react-native\/(?:Libraries|src)\/.+|react-native\/asset-registry|@react-native\/assets-registry\/registry)$/.exec(
      source.split('?')[0]?.replaceAll('\\', '/') ?? '',
    )
  return match?.[1]
    .replace(/\.[cm]?[jt]sx?$/, '')
    .replace(/\.(?:native|web|ios|android)$/, '')
    .replace(/^react-native\/src\/asset-registry$/, 'react-native/asset-registry')
}

export interface RnDeepImportModulePaths {
  bridgeModule: string
  upstreamModule: string
  reactShimModule: string
  reactNativeModule?: string
}

export function rnDeepImportVirtualSource(
  stubFile: string,
  paths: RnDeepImportModulePaths,
): string {
  const b = JSON.stringify(paths.bridgeModule)
  const u = JSON.stringify(paths.upstreamModule)
  const r = JSON.stringify(paths.reactShimModule)
  const rn = JSON.stringify(paths.reactNativeModule ?? 'react-native')
  switch (stubFile) {
    case 'rn-libraries/PressabilityPlatform.ts':
      return `export { Platform as default, PixelRatio } from ${b}`
    case 'rn-libraries/BatchedBridge.ts':
      return `export { BatchedBridge as default } from ${b}`
    case 'rn-libraries/NativeModules.ts':
      return `export { NativeModules as default } from ${rn}`
    case 'rn-libraries/AssetRegistry.ts':
      return `export { AssetRegistry as default, AssetRegistry, registerAsset, getAssetByID, bindGuestAssetRegistry, resetHostAssetRegistry } from ${b}`
    case 'rn-libraries/TextInputState.ts':
      // a plain object, as react native exports it: @expo/ui replaces its functions
      return `import { TextInputState } from ${b}\nexport default { ...TextInputState }`
    case 'rn-libraries/usePressability.ts':
      return `export { usePressability as default } from ${u}`
    case 'rn-libraries/NativeEventEmitter.ts':
      return `export { NativeEventEmitter as default, NativeEventEmitter } from ${b}`
    case 'rn-libraries/EventEmitter.ts':
      return `export { EventEmitter as default } from ${u}`
    case 'rn-libraries/RCTNetworking.ts':
      return `export { RCTNetworking as default } from ${b}`
    case 'rn-libraries/RCTDeviceEventEmitter.ts':
      return `export { RCTDeviceEventEmitter as default, RCTDeviceEventEmitter } from ${b}`
    case 'rn-libraries/Pressability.ts':
      return `export { default } from ${u}\nexport { drainPendingPressabilityReleases } from ${b}`
    case 'rn-libraries/PressabilityDebug.ts':
      return `import { PressabilityDebug } from ${u}\nexport const { PressabilityDebugView, isEnabled, setEnabled } = PressabilityDebug`
    case 'rn-libraries/ReactFabric.ts':
      return `export { ReactFabric as default, findNodeHandle, findHostInstance_DEPRECATED, fabricDispatchCommand as dispatchCommand, sendAccessibilityEvent } from ${b}`
    case 'rn-libraries/ReactFabricPublicInstance.ts':
      return `export { ReactFabricPublicInstance as default, getInternalInstanceHandleFromPublicInstance, getNodeFromPublicInstance } from ${b}`
    case 'rn-libraries/ReactNative.ts':
      return `export { ReactNativeRenderer as default, findNodeHandle, findHostInstance_DEPRECATED, fabricDispatchCommand as dispatchCommand, sendAccessibilityEvent, render, unmountComponentAtNode, createPortal } from ${b}`
    case 'rn-libraries/ReactNativeViewConfigRegistry.ts':
      return `import { hostViewConfigRegistry, createReactNativeViewConfigRegistry } from ${b}\nexport { createReactNativeViewConfigRegistry }\nexport const { customBubblingEventTypes, customDirectEventTypes, register, get } = hostViewConfigRegistry\nexport default hostViewConfigRegistry.default`
    case 'rn-libraries/AppContainer.ts':
      return `import { createAppContainer } from ${u}\nimport { DeviceEventEmitter, RootTagContext, StyleSheet, View } from ${rn}\nimport * as react from ${r}\nexport default createAppContainer(react, { DeviceEventEmitter, RootTagContext, StyleSheet, View }, process.env.NODE_ENV !== 'production')`
    case 'rn-libraries/AppRegistry.ts':
      return `import { appRegistryModule, AppRegistry } from ${b}\nexport const { setWrapperComponentProvider, registerComponent, registerConfig, getAppKeys, getApplication, runApplication, unmountApplicationComponentAtRootTag, registerHeadlessTask, registerCancellableHeadlessTask, startHeadlessTask, cancelHeadlessTask } = appRegistryModule\nexport { AppRegistry }\nexport default AppRegistry`
    case 'rn-libraries/registerCallableModule.ts':
      return `export { registerCallableModule as default, registerCallableModule } from ${u}`
    case 'rn-libraries/RendererImplementation.ts':
      return `export { RendererImplementation as default, dispatchCommand, findHostInstance_DEPRECATED, findNodeHandle, sendAccessibilityEvent, unmountComponentAtNodeAndRemoveContainer, unstable_batchedUpdates, getNodeFromInternalInstanceHandle, getPublicInstanceFromInternalInstanceHandle, getPublicInstanceFromRootTag, isChildPublicInstance, isProfilingRenderer, renderElement } from ${b}`
    case 'rn-libraries/RendererProxy.ts':
      return `export { RendererImplementation as default, dispatchCommand, findHostInstance_DEPRECATED, findNodeHandle, sendAccessibilityEvent, unmountComponentAtNodeAndRemoveContainer, unstable_batchedUpdates, getNodeFromInternalInstanceHandle, getPublicInstanceFromInternalInstanceHandle, getPublicInstanceFromRootTag, isChildPublicInstance, isProfilingRenderer, renderElement } from ${b}`
    case 'rn-libraries/getDevServer.ts':
      return `export { hostGetDevServer as default, hostGetDevServer as getDevServer, createGetDevServer } from ${b}`
    case 'rn-libraries/codegenNativeCommands.ts':
      return `export { codegenNativeCommands as default, codegenNativeCommands } from ${u}`
    case 'rn-libraries/codegenNativeComponent.ts':
      return `export { requireNativeComponent as default, requireNativeComponent as codegenNativeComponent } from ${rn}`
    case 'rn-libraries/ViewNativeComponent.ts':
      return `import { requireNativeComponent } from ${rn}\nimport { codegenNativeCommands } from ${u}\nexport const Commands = codegenNativeCommands({ supportedCommands: ['hotspotUpdate', 'setPressed'] })\nexport default requireNativeComponent('RCTView')`
    case 'rn-libraries/TextNativeComponent.ts':
      return `export { unstable_NativeText as NativeText, unstable_NativeText as NativeVirtualText, unstable_NativeText as NativeSelectableText } from ${rn}`
    case 'rn-libraries/AssetSourceResolver.ts':
      return `export { AssetSourceResolver as default } from ${u}`
    case 'rn-libraries/resolveAssetSource.ts':
      return `export { resolveAssetSource as default, resolveAssetSource, addCustomSourceTransformer, setCustomSourceTransformer, pickScale } from ${b}`
    case 'rn-libraries/ViewConfigIgnore.ts':
      return `import { ViewConfigIgnore } from ${u}\nexport const { DynamicallyInjectedByGestureHandler, ConditionallyIgnoredEventHandlers, isIgnored } = ViewConfigIgnore`
    case 'rn-libraries/NativeComponentRegistry.ts':
      return `import { requireNativeComponent } from ${rn}\nimport { createNativeComponentRegistry } from ${b}\nconst reg = createNativeComponentRegistry(requireNativeComponent)\nexport const { get, getWithFallback_DEPRECATED, setRuntimeConfigProvider, unstable_hasStaticViewConfig } = reg\nexport default reg`
    case 'rn-libraries/NativeSourceCode.ts':
      return `export { hostNativeSourceCode as default, createNativeSourceCode } from ${b}`
    case 'rn-libraries/NativeStatusBarManagerAndroid.ts':
      return `export { hostNativeStatusBarManagerAndroid as default, createNativeStatusBarManagerAndroid } from ${b}`
    default:
      throw new Error(`Unknown React Native deep import stub: ${stubFile}`)
  }
}
