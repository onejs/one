declare const module: { exports: Record<string, unknown> }
declare function require(id: string): Record<string, unknown>

const { DeviceEventEmitter } = require('./native-events')
const def = (value: Record<string, unknown>) =>
  Object.hasOwn(value, 'default') ? value.default : value

const nativeModules = {
  DeviceEventEmitter: () => DeviceEventEmitter,
  Easing: () => def(require('react-native/Libraries/Animated/Easing')),
  NativeEventEmitter: () =>
    def(require('react-native/Libraries/EventEmitter/NativeEventEmitter')),
  findNodeHandle: () =>
    require('@one/runtime/react-native/native-renderer').findNodeHandle,
  UIManager: () => def(require('./native-ui-manager')),
  Platform: () => def(require('react-native/Libraries/Utilities/Platform')),
  Dimensions: () => def(require('react-native/Libraries/Utilities/Dimensions')),
  PixelRatio: () => def(require('react-native/Libraries/Utilities/PixelRatio')),
  StyleSheet: () => def(require('react-native/Libraries/StyleSheet/StyleSheetExports')),
  BackHandler: () => def(require('react-native/Libraries/Utilities/BackHandler')),
  I18nManager: () => def(require('react-native/Libraries/ReactNative/I18nManager')),
  AppState: () => def(require('react-native/Libraries/AppState/AppState')),
  Appearance: () => require('react-native/Libraries/Utilities/Appearance'),
  Linking: () => def(require('react-native/Libraries/Linking/Linking')),
  Alert: () => def(require('react-native/Libraries/Alert/Alert')),
  processColor: () => def(require('react-native/Libraries/StyleSheet/processColor')),
  PlatformColor: () =>
    require('react-native/Libraries/StyleSheet/PlatformColorValueTypes').PlatformColor,
  DynamicColorIOS: () =>
    require('react-native/Libraries/StyleSheet/PlatformColorValueTypesIOS')
      .DynamicColorIOS,
  NativeModules: () => require('./native-registry').NativeModules,
  TurboModuleRegistry: () => require('./native-registry').TurboModuleRegistry,
}

// some services initialize native modules that a plain app does not link
for (const [name, get] of Object.entries(nativeModules))
  Object.defineProperty(module.exports, name, { enumerable: true, get })
