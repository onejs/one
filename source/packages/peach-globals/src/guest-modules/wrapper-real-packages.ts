// aliases registered before native packages load. keep this table independent
// of stub resolution data so editing an ordinary stub does not change preloads.

export type CompatWrapperRealPackageEntry = {
  specifier: string
  packageName: string
}

export const SOOTSIM_COMPAT_WRAPPER_REAL_PACKAGES = {
  expoCodedError: {
    specifier: '@peach-internal/expo-coded-error',
    packageName: 'expo-modules-core/build/errors/CodedError.js',
  },
  expoBrowserUuid: {
    specifier: '@peach-internal/expo-browser-uuid',
    packageName: 'expo-modules-core/build/uuid/index.web.js',
  },
  expoSharedObjectHook: {
    specifier: '@peach-internal/expo-shared-object-hook',
    packageName: 'expo-modules-core/build/hooks/useReleasingSharedObject.js',
  },
} as const satisfies Record<string, CompatWrapperRealPackageEntry>

// native host helpers consume upstream javascript through the same resolver map
// as wrappers, without replacing that javascript with a native seam.
export const PEACH_REACT_NATIVE_UPSTREAM_MODULES = {
  reactNativeBatchedBridge: {
    specifier: '@peach-internal/react-native/BatchedBridge/BatchedBridge',
    packageName: 'react-native/Libraries/BatchedBridge/BatchedBridge.js',
  },
  reactNativeStyleAttributes: {
    specifier: '@peach-internal/react-native/Components/View/ReactNativeStyleAttributes',
    packageName: 'react-native/Libraries/Components/View/ReactNativeStyleAttributes.js',
  },
  reactNativeProcessColor: {
    specifier: '@peach-internal/react-native/StyleSheet/processColor',
    packageName: 'react-native/Libraries/StyleSheet/processColor.js',
  },
} as const satisfies Record<string, CompatWrapperRealPackageEntry>

export const PEACH_UPSTREAM_MODULES = {
  ...SOOTSIM_COMPAT_WRAPPER_REAL_PACKAGES,
  ...PEACH_REACT_NATIVE_UPSTREAM_MODULES,
}
