import type { BarBadge, BarImage, BarTextStyle, MenuElement } from './container-record'

// the declared shape of a container record (native/core/containers/container_record.h).
// ContainerRecord.write walks a value in field order, and
// scripts/generate/container-records.ts generates the native reader structs from
// the same declaration, so a host passes its spec as a plain object

declare const valueType: unique symbol
type FieldSpec =
  | { kind: 'string'; fallback?: string }
  | { kind: 'flag'; fallback: boolean }
  | {
      kind:
        | 'number'
        | 'optionalNumber'
        | 'optionalFlag'
        | 'color'
        | 'barImage'
        | 'barTextStyle'
        | 'barBadge'
        | 'menu'
    }
  // an ordinal; a named choice generates an enum class, else a uint8_t
  | { kind: 'choice'; values: readonly string[]; name?: string }
  | { kind: 'struct'; struct: RecordStruct; optional: boolean }
  | { kind: 'list'; of: Field; optional: boolean }
export type Field<V = unknown> = FieldSpec & {
  // written after fields a published reader already reads, so that reader skips it
  appended?: true
  readonly [valueType]?: { value: V }
}
type Fields = Readonly<Record<string, Field>>
export type RecordStruct = {
  name: string
  fields: Fields
  // a tagged struct writes its tag's ordinal, the shared fields, then its case's fields
  tag?: { values: readonly string[]; cases: Readonly<Record<string, Fields>> }
}
export type Schema<V> = RecordStruct & { readonly [valueType]?: { value: V } }

type FieldValue<F> = F extends { readonly [valueType]?: { value: infer V } } ? V : never
type Optional<F extends Fields> = {
  [K in keyof F]: undefined extends FieldValue<F[K]> ? K : never
}[keyof F]
type FieldsValue<F extends Fields> = {
  [K in Exclude<keyof F, Optional<F>>]: FieldValue<F[K]>
} & { [K in Optional<F>]?: FieldValue<F[K]> }
export type RecordValue<S> = S extends { readonly [valueType]?: { value: infer V } }
  ? V
  : never

export const string = (fallback?: string): Field<string | null | undefined> => ({
  kind: 'string',
  fallback,
})
export const number: Field<number> = { kind: 'number' }
export const optionalNumber: Field<number | null | undefined> = { kind: 'optionalNumber' }
export const flag = (fallback = false): Field<boolean | undefined> => ({
  kind: 'flag',
  fallback,
})
export const optionalFlag: Field<boolean | null | undefined> = { kind: 'optionalFlag' }
// a color as processColor answers it: 0xAARRGGBB, or { semantic: names }
export const color: Field<unknown> = { kind: 'color' }
export const barImage: Field<BarImage | undefined> = { kind: 'barImage' }
export const barTextStyle: Field<BarTextStyle | undefined> = { kind: 'barTextStyle' }
export const barBadge: Field<BarBadge | undefined> = { kind: 'barBadge' }
export const menu: Field<MenuElement> = { kind: 'menu' }
export const choice = <const T extends string>(
  values: readonly T[],
  name?: string,
): Field<T | null | undefined> => ({ kind: 'choice', values, name })

export const struct = <const F extends Fields>(
  name: string,
  fields: F,
): Schema<FieldsValue<F>> => ({ name, fields })
// a struct whose tag picks which further fields it carries
export const tagged = <
  const F extends Fields,
  const C extends Readonly<Record<string, Fields>>,
>(
  name: string,
  fields: F,
  cases: C,
): Schema<
  { [T in keyof C]: { type: T } & FieldsValue<F> & FieldsValue<C[T]> }[keyof C]
> => ({
  name,
  fields,
  tag: { values: Object.keys(cases), cases },
})
export const inline = <V>(schema: Schema<V>): Field<V> => ({
  kind: 'struct',
  struct: schema,
  optional: false,
})
export const optional = <V>(schema: Schema<V>): Field<V | null | undefined> => ({
  kind: 'struct',
  struct: schema,
  optional: true,
})
export const list = <V>(of: Field<V>): Field<readonly V[]> => ({
  kind: 'list',
  of,
  optional: false,
})
export const appended = <V>(field: Field<V>): Field<V> => ({ ...field, appended: true })
// a list that may be absent, apart from empty
export const optionalList = <V>(
  of: Field<V>,
): Field<readonly V[] | null | undefined> => ({
  kind: 'list',
  of,
  optional: true,
})

// react-native-screens' ios tabs (RNSTabsHostIOS and its RNSTabsScreenIOS
// children) as the host config writes them (shared/ios/native-tabs.ts), read by every tabs host
const tabItemState = struct('TabItemState', {
  tabBarItemTitleFontFamily: string(),
  tabBarItemTitleFontSize: optionalNumber,
  tabBarItemTitleFontWeight: string(),
  tabBarItemTitleFontStyle: string(),
  tabBarItemTitleFontColor: color,
  tabBarItemTitlePositionAdjustment: optional(
    struct('TabTitleOffset', { horizontal: optionalNumber, vertical: optionalNumber }),
  ),
  tabBarItemIconColor: color,
  tabBarItemBadgeBackgroundColor: color,
  tabBarItemBadgeTextColor: color,
})
const tabItemAppearance = struct('TabItemAppearance', {
  normal: optional(tabItemState),
  selected: optional(tabItemState),
  focused: optional(tabItemState),
  disabled: optional(tabItemState),
})
const tabAppearance = struct('TabAppearance', {
  tabBarBackgroundColor: color,
  tabBarShadowColor: color,
  tabBarBlurEffect: string(),
  stacked: optional(tabItemAppearance),
  inline: optional(tabItemAppearance),
  compactInline: optional(tabItemAppearance),
})
const tabScreen = struct('TabScreen', {
  node: number,
  key: string(''),
  title: string(),
  badge: string(),
  prevent: flag(),
  testID: string(),
  label: string(),
  popToRoot: flag(true),
  scrollToTop: flag(true),
  customReselect: flag(),
  systemItem: string(),
  search: flag(),
  group: optional(
    struct('TabGroup', {
      children: list(string('')),
      allowsReordering: flag(),
      sidebarAppearance: string(),
    }),
  ),
  placement: string(),
  allowsHiding: optionalFlag,
  searchAutoFocus: flag(),
  tabBarHidden: optionalFlag,
  tabBarHiddenAnimationEnabled: optionalFlag,
  hiddenTransition: choice(['system', 'attached'], 'TabHiddenTransition'),
  hasBottomAccessory: optionalFlag,
  icon: barImage,
  selectedIcon: barImage,
  // a OneTabIcon child the tab bar renders to a template image, in place of icon
  iconNode: optionalNumber,
  selectedIconNode: optionalNumber,
  standardAppearance: optional(tabAppearance),
  scrollEdgeAppearance: optional(tabAppearance),
  style: choice(['unspecified', 'light', 'dark'], 'TabStyle'),
})
export const TABS = struct('Tabs', {
  requestKey: string(''),
  requestBase: number,
  rejectStale: flag(),
  tabBarHidden: optionalFlag,
  tabBarHiddenAnimationEnabled: flag(true),
  tint: color,
  background: color,
  colorScheme: choice(['inherit', 'light', 'dark']),
  minimize: choice(['automatic', 'onScrollDown', 'onScrollUp', 'never']),
  mode: choice(['automatic', 'tabBar', 'tabSidebar']),
  sidebarPlacement: choice(['automatic', 'sidebar', 'tabBar']),
  accessory: optionalNumber,
  // a OneTabBar child drawn in place of the system tab bar
  bar: optionalNumber,
  transitioningDelegate: string(),
  customizationIdentifier: string(),
  compactTabIdentifiers: optionalList(string('')),
  prominentScreenKey: string(),
  nativeDefaults: flag(),
  screens: list(inline(tabScreen)),
  layoutDirection: appended(choice(['inherit', 'ltr', 'rtl'])),
})

// react-native-screens' ios native stack as One's uikit stack drives it
// (shared/ios/uikit-stack.tsx): the mounted routes with their header,
// presentation and window traits, or one search bar command. names follow
// react navigation's options
const font = { fontFamily: string(), fontSize: optionalNumber }
// a header bar item (react navigation's HeaderItem as RNSBarButtonItem reads it)
const barButton = {
  label: string(),
  disabled: flag(),
  selected: optionalFlag,
  variant: string(),
  width: optionalNumber,
  accessibilityLabel: string(),
  accessibilityHint: string(),
  sharesBackground: optionalFlag,
  hidesSharedBackground: optionalFlag,
  changesSelectionAsPrimaryAction: optionalFlag,
  identifier: string(),
  tintColor: color,
  image: barImage,
  badge: barBadge,
  labelStyle: barTextStyle,
}
// index is the item's place on its side, which names its actions
const headerItem = tagged(
  'StackHeaderItem',
  { index: number },
  {
    spacing: { spacing: number },
    picker: {
      selectedIndex: optionalNumber,
      choices: list(
        inline(
          struct('StackPickerChoice', {
            label: string(),
            disabled: flag(),
            image: barImage,
          }),
        ),
      ),
    },
    // a mounted view at its measured size
    custom: {
      node: number,
      hidesSharedBackground: optionalFlag,
      width: optionalNumber,
      height: optionalNumber,
    },
    button: barButton,
    menu: { ...barButton, menu },
  },
)
const stackHeader = struct('StackHeader', {
  nativeDefaults: flag(),
  transparent: optionalFlag,
  blurEffect: string(),
  shadowVisible: optionalFlag,
  backTitle: string(),
  backIcon: barImage,
  backTitleStyle: optional(struct('StackBackTitleStyle', font)),
  backVisible: optionalFlag,
  backMenuEnabled: flag(true),
  backButtonDisplayMode: string('default'),
  navigationItemStyle: string('navigator'),
  minimizationBehavior: string(),
  restorationBehavior: string(),
  safeAreaAdjustment: string(),
  titleView: optional(headerItem),
  titleStyle: barTextStyle,
  largeTitleEnabled: optionalFlag,
  largeTitleStyle: barTextStyle,
  largeBackgroundColor: color,
  largeTitleShadowVisible: optionalFlag,
  leftItems: list(inline(headerItem)),
  rightItems: list(inline(headerItem)),
})
const stackSheet = struct('StackSheet', {
  detents: optionalList(number),
  contentHeight: number,
  undimmed: optionalNumber,
  initial: optionalNumber,
  grabberVisible: optionalFlag,
  cornerRadius: optionalNumber,
  expandsWhenScrolledToEdge: optionalFlag,
  selected: optionalNumber,
  preferredWidth: optionalNumber,
  widthFollowsPreferredContentSizeWhenEdgeAttached: optionalFlag,
  prefersPageSizing: optionalFlag,
  sourceIdentifier: string(),
  // a UIBlurEffect style, else glass
  backgroundEffects: optionalList(
    inline(
      struct('StackSheetEffect', {
        detent: number,
        blur: string(),
        glassStyle: string(),
        tintColor: color,
        interactive: optionalFlag,
      }),
    ),
  ),
  edgeAttached: optionalFlag,
  placement: string(),
})
const stackPopover = struct('StackPopover', {
  preferredContentSize: optional(struct('StackSize', { width: number, height: number })),
  permittedArrowDirections: optionalList(string('')),
  passthroughViewIdentifiers: optionalList(string('')),
  sourceIdentifier: string(),
  sourceBarButtonItemIdentifier: string(),
  sourceRect: optional(
    struct('StackRect', { x: number, y: number, width: number, height: number }),
  ),
})
const stackZoom = struct('StackZoom', {
  zoomTransitionSourceIdentifier: string(),
  sourceBarButtonItemIdentifier: string(),
  dismissalBoundsRect: optional(
    struct('StackZoomBounds', {
      minX: optionalNumber,
      maxX: optionalNumber,
      minY: optionalNumber,
      maxY: optionalNumber,
    }),
  ),
})
const stackRoute = struct('StackRoute', {
  key: string(''),
  name: string(),
  node: number,
  title: string(''),
  subtitle: string(),
  headerHidden: flag(),
  headerInsetsContent: flag(),
  searchBar: optional(
    struct('StackSearchBar', {
      placeholder: string(),
      autoCapitalize: string(),
      hideWhenScrolling: optionalFlag,
      obscureBackground: optionalFlag,
      hideNavigationBar: optionalFlag,
      cancelButtonText: string(),
      barTintColor: color,
      tintColor: color,
      textColor: color,
      placement: string(),
      allowToolbarIntegration: optionalFlag,
      inputType: string(),
    }),
  ),
  header: inline(stackHeader),
  presentation: string('card'),
  preferredTransition: string(),
  transitioningDelegate: string(),
  adaptivePresentation: string(),
  animation: string('default'),
  animationDuration: optionalNumber,
  replaceWithPop: flag(),
  gestureEnabled: flag(true),
  hidesBottomBarWhenPushed: optionalFlag,
  keyboardHandlingEnabled: optionalFlag,
  verticalGesture: flag(),
  fullScreenGestureEnabled: optionalFlag,
  fullScreenGestureShadowEnabled: flag(true),
  animationMatchesGesture: optionalFlag,
  gestureResponseDistance: optional(
    struct('StackGestureDistance', {
      start: optionalNumber,
      end: optionalNumber,
      top: optionalNumber,
      bottom: optionalNumber,
    }),
  ),
  scrollEdgeEffects: optional(
    struct('StackEdgeEffects', {
      top: string(),
      bottom: string(),
      left: string(),
      right: string(),
    }),
  ),
  windowTraits: inline(
    struct('StackWindowTraits', {
      statusBarStyle: string(),
      statusBarHidden: optionalFlag,
      statusBarAnimation: string(),
      autoHideHomeIndicator: optionalFlag,
      orientation: string(),
    }),
  ),
  guardsRemoval: optionalFlag,
  sheet: optional(stackSheet),
  popover: optional(stackPopover),
  zoom: optional(stackZoom),
  colors: inline(
    struct('StackColors', {
      tint: color,
      title: color,
      background: color,
      backgroundExplicit: flag(),
    }),
  ),
})
export const STACK = struct('Stack', {
  // focus, blur, clearText, cancelSearch, setText or toggleCancelButton
  searchCommand: optional(
    struct('StackSearchCommand', {
      key: string(''),
      sequence: number,
      name: string(''),
      text: string(),
      show: optionalFlag,
    }),
  ),
  routes: list(inline(stackRoute)),
  // the navigation bar's overrideUserInterfaceStyle
  userInterfaceStyle: appended(string()),
})

// One's OneSwiftHost, a swift package view a desktop host places for its swift
// guest; written natively, by the host that receives the swiftView call
export const SWIFT_HOST = struct('SwiftHost', {
  packageName: string(''),
  view: string(''),
  contractHash: string(''),
  props: string(''),
  fill: flag(),
})
