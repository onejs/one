declare const module: { exports: Record<string, unknown> }
declare const __ONE_RN_ASSET_REGISTRY__: boolean
declare const __ONE_RN_EXTERNAL_ABORT__: boolean
declare function require(id: './native-registry'): typeof import('./native-registry')
declare function require(id: string): Record<string, unknown>
require('@react-native/js-polyfills/error-guard')
require('./native-encoding')
require('./native-scheduler')
require('react-native/Libraries/Core/setUpGlobals')
if (typeof globalThis.fetch !== 'function')
  require('react-native/Libraries/Network/fetch')
const { TurboModuleRegistry } = require('./native-registry')
if (typeof globalThis.AbortController !== 'function') {
  if (__ONE_RN_EXTERNAL_ABORT__) {
    const {
      AbortController,
      AbortSignal,
    } = require('abort-controller/dist/abort-controller')
    Object.assign(globalThis, { AbortController, AbortSignal })
  } else {
    const c = require('react-native/src/private/webapis/dom/abort-api/AbortController')
    const s = require('react-native/src/private/webapis/dom/abort-api/AbortSignal')
    Object.assign(globalThis, {
      AbortController: c.AbortController,
      AbortSignal: s.AbortSignal_public,
    })
  }
}
// keep lazy and direct exports on the same object when Bun bundles this CommonJS module
const reactNative = module.exports
const def = (m: Record<string, unknown>) => (Object.hasOwn(m, 'default') ? m.default : m)
const lazy = (name: string, load: () => unknown) =>
  Object.defineProperty(reactNative, name, {
    enumerable: true,
    configurable: true,
    get() {
      const value = load()
      return (
        Object.defineProperty(reactNative, name, { enumerable: true, value }), value
      )
    },
  })
const lazyFrom = (names: string, load: () => Record<string, unknown>) =>
  names.split(' ').forEach((name) => lazy(name, () => load()[name]))
reactNative.TurboModuleRegistry = TurboModuleRegistry
reactNative.unstable_batchedUpdates = <T>(fn: (value: T) => void, value: T) => {
  fn(value)
}
lazyFrom(
  'Easing NativeEventEmitter findNodeHandle UIManager BackHandler I18nManager AppState Appearance Linking Alert processColor PlatformColor DynamicColorIOS',
  () => require('./native-modules'),
)
lazyFrom(
  'Button ActivityIndicator useWindowDimensions useColorScheme KeyboardAvoidingView Share ActionSheetIOS AccessibilityInfo FlatList unstable_VirtualView VirtualViewMode SectionList LogBox DrawerLayoutAndroid DevSettings',
  () => require('./native-surface'),
)
lazyFrom(
  'PanResponder TouchableHighlight TouchableWithoutFeedback TouchableNativeFeedback Touchable usePressability Switch',
  () => require('@one/runtime/react-native/gesture-adapters'),
)
lazyFrom('requireNativeComponent codegenNativeComponent codegenNativeCommands', () =>
  require('./native-component-registry'),
)
const direct: Record<string, () => unknown> = {
  View: () => require('@one/runtime/react-native/View').View,
  Text: () => require('@one/runtime/react-native/Text').Text,
  NativeView: () => require('@one/runtime/react-native/native-view').NativeView,
  NativeText: () => require('@one/runtime/react-native/native-text').NativeText,
  DeviceEventEmitter: () => require('./native-events').DeviceEventEmitter,
  NativeModules: () => require('./native-registry').NativeModules,
  Networking: () => def(require('react-native/Libraries/Network/RCTNetworking')),
  ...(__ONE_RN_ASSET_REGISTRY__ && {
    AssetRegistry: () =>
      require('react-native/src/private/assets/AssetRegistry').AssetRegistry,
  }),
  LayoutAnimation: () =>
    def(require('react-native/Libraries/LayoutAnimation/LayoutAnimation')),
  Modal: () => def(require('react-native/Libraries/Modal/Modal')),
  Platform: () => def(require('react-native/Libraries/Utilities/Platform')),
  RefreshControl: () =>
    def(require('react-native/Libraries/Components/RefreshControl/RefreshControl')),
  Dimensions: () => def(require('react-native/Libraries/Utilities/Dimensions')),
  PixelRatio: () => def(require('react-native/Libraries/Utilities/PixelRatio')),
  StyleSheet: () => def(require('react-native/Libraries/StyleSheet/StyleSheetExports')),
  StatusBar: () => def(require('react-native/Libraries/Components/StatusBar/StatusBar')),
  AppRegistry: () =>
    require('react-native/Libraries/ReactNative/AppRegistry').AppRegistry,
  SafeAreaView: () => require('@one/runtime/ios/native-safe-area').NativeSafeAreaViewHost,
  Pressable: () => def(require('react-native/Libraries/Components/Pressable/Pressable')),
  TouchableOpacity: () =>
    def(require('react-native/Libraries/Components/Touchable/TouchableOpacity')),
  NativeComponentRegistry: () => require('./native-component-registry'),
  ScrollView: () => require('@one/runtime/react-native/scroll-view').ScrollView,
  Animated: () => require('./animated'),
  useAnimatedValue: () => require('./animated').useAnimatedValue,
  Keyboard: () => def(require('react-native/Libraries/Components/Keyboard/Keyboard')),
  Settings: () => def(require('react-native/Libraries/Settings/Settings')),
  Image: () => def(require('react-native/Libraries/Image/Image')),
  TextInput: () => def(require('react-native/Libraries/Components/TextInput/TextInput')),
  InputAccessoryView: () =>
    def(require('react-native/Libraries/Components/TextInput/InputAccessoryView')),
}
for (const [name, load] of Object.entries(direct)) lazy(name, load)
