import {
  createContext,
  type ComponentType,
  type Context,
  type ReactNode,
  type Ref,
  type RefObject,
  startTransition,
  useContext,
  useEffect,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react'
import {
  defaultStackAnimations,
  dispatchHeaderSearch,
  nativeStackAnimations,
  type HeaderBadge,
  type HeaderItem,
  type HeaderSearchOptions,
  type MenuEntry,
  type UIKitStackOptions,
} from '../../../one-v3/src/router/uikitStackTypes'
import { flattenStyleObject } from '../globals/flatten-style'
import { bindNumber, bindStyleValue, coreValue, flushBindings } from '../value/client'
import {
  Box,
  runWithDiscreteEventPriority,
  type PeachInstance,
} from '../web/react-client'
import { BarAppearanceContext, barImageSource } from './bar-appearance'
import {
  ContainerKind,
  ContainerRecord,
  type BarImage,
  type MenuElement,
} from './container-record'
import { STACK, type RecordValue } from './container-schema'
import { NativeContainer, type ContainerEvent } from './native-container'
import {
  NativeSafeAreaProviderHost as NativeSafeAreaProvider,
  type NativeInsetsEvent,
} from './native-safe-area'
import { NativeZoomContext, type ZoomSpec, type ZoomRegistration } from './native-zoom'
import { TabBarHeightContext } from './stack-header-contexts'
import { UIKitRouteActivity } from './uikit-route-activity'
import type {
  ColorValue as OneColorValue,
  TextStyle as OneTextStyle,
  ViewStyle as OneViewStyle,
} from '../../../one-v3/src/style/nativeStyleTypes'
import type {} from '../native/hostCallContract'
type ColorValue = OneColorValue | (symbol & { __NativeColorValue__: string })
type TextStyle =
  | OneTextStyle<ColorValue>
  | {
      color?: ColorValue
      fontFamily?: string
      fontSize?: number
      fontWeight?: string | number
    }
type ViewStyle = OneViewStyle<ColorValue> | { backgroundColor?: ColorValue }
type Options = UIKitStackOptions<ColorValue, TextStyle, ViewStyle>
type StackHeaderItem = HeaderItem<ColorValue, TextStyle>
type SafeAreaInsets = { top: number; right: number; bottom: number; left: number }

// the route's own native node, for a native handle rendered beside its content
export const UIKitRouteHost = createContext<RefObject<PeachInstance | null> | null>(null)
const NoInsets = createContext<SafeAreaInsets | null>(null)

interface Descriptor {
  route: { key: string; name: string }
  options: Options
  guardsRemoval?: boolean
  hasNestedLayout?: boolean
  canGoBack(): boolean
  render(): ReactNode
  // rendered beside the route's activity so a covered screen keeps its native handles
  renderNativeHandle?(): ReactNode
  renderHeader?(): ReactNode
  wrapHeader?(children: ReactNode): ReactNode
}

export interface StackAppearance {
  colors: {
    primary: ColorValue
    card: ColorValue
    background: ColorValue
    text: ColorValue
    notification: ColorValue
  }
  fonts: { regular: { fontWeight: string }; bold: { fontWeight: string } }
  foreground(background: ColorValue): unknown
  largeTitleClassName?: string
  userInterfaceStyle?: 'light' | 'dark'
}

type HeaderMetrics = {
  landscape: boolean
  modalPresentation: boolean
  topInset: number
  scale: number
}

export interface StackChrome {
  height: Context<number | undefined>
  shown: Context<boolean>
  // the router's safe-area insets, which a route below an opaque header reports
  // without the top it already pads, as a view below an opaque bar does in uikit
  insets?: Context<SafeAreaInsets | null>
  nativeDefaults?: boolean
  animation?: ComponentType<{ height: number; children: ReactNode }>
  initialHeight(metrics: HeaderMetrics): number
  resolveSheet(options: Options, contentHeight: number): SheetConfiguration
}

export interface SheetConfiguration {
  detents?: number[]
  contentHeight: number
  undimmed?: number
  initial?: number
  grabberVisible?: boolean
  cornerRadius?: number
  expandsWhenScrolledToEdge?: boolean
}

interface Props {
  style?: OneViewStyle
  host?: Ref<PeachInstance>
  state: { routes: readonly { key: string; name: string }[]; index: number }
  descriptors: Record<string, Descriptor>
  appearance: StackAppearance
  chrome: StackChrome
  dismiss(count: number, completedNatively: boolean): void
  onTransition?(
    event: 'transitionStart' | 'transitionEnd',
    key: string,
    closing: boolean,
  ): void
  onGestureCancel?(key: string): void
  onDetentChange?(key: string, index: number): void
}
// keyed by the option types, so a name they gain or lose without a host here fails to compile
const supportedOptions = new Set(
  Object.keys({
    title: true,
    headerTitle: true,
    headerSubtitle: true,
    headerBackground: true,
    headerTitleStyle: true,
    headerTitleAlign: true,
    headerLargeTitleEnabled: true,
    headerLargeTitleStyle: true,
    headerLargeStyle: true,
    headerLargeTitleShadowVisible: true,
    headerLeft: true,
    headerRight: true,
    headerShown: true,
    headerTintColor: true,
    headerStyle: true,
    contentStyle: true,
    inactive: true,
    popover: true,
    adaptivePresentation: true,
    transitioningDelegate: true,
    headerTransparent: true,
    headerBlurEffect: true,
    headerShadowVisible: true,
    headerBackTitle: true,
    headerBackIcon: true,
    headerBackTitleStyle: true,
    headerBackVisible: true,
    headerBackButtonMenuEnabled: true,
    headerBackButtonDisplayMode: true,
    headerNavigationItemStyle: true,
    headerMinimizationBehavior: true,
    headerRestorationBehavior: true,
    safeAreaAdjustment: true,
    headerLeftBackgroundVisible: true,
    headerRightBackgroundVisible: true,
    unstable_headerInsets: true,
    presentation: true,
    preferredTransition: true,
    animation: true,
    animationDuration: true,
    animationTypeForReplace: true,
    gestureEnabled: true,
    hidesBottomBarWhenPushed: true,
    keyboardHandlingEnabled: true,
    gestureDirection: true,
    fullScreenGestureEnabled: true,
    fullScreenGestureShadowEnabled: true,
    animationMatchesGesture: true,
    gestureResponseDistance: true,
    scrollEdgeEffects: true,
    statusBarStyle: true,
    statusBarHidden: true,
    statusBarAnimation: true,
    autoHideHomeIndicator: true,
    orientation: true,
    sheetAllowedDetents: true,
    sheetLargestUndimmedDetentIndex: true,
    sheetGrabberVisible: true,
    sheetCornerRadius: true,
    sheetExpandsWhenScrolledToEdge: true,
    sheetInitialDetentIndex: true,
    sheetSelectedDetentIndex: true,
    sheetPreferredContentSizeWidth: true,
    sheetWidthFollowsPreferredContentSizeWhenEdgeAttached: true,
    sheetPrefersPageSizing: true,
    sheetSourceIdentifier: true,
    sheetBackgroundEffect: true,
    sheetPrefersEdgeAttachedInCompactHeight: true,
    sheetPlacement: true,
    sheetShouldOverflowTopInset: true,
    sheetResizeAnimationEnabled: true,
    sheetElevation: true,
    unstable_sheetFooter: true,
    unstable_headerLeftItems: true,
    unstable_headerRightItems: true,
    headerSearchBarOptions: true,
  } satisfies Record<keyof Options, true>),
)
const supportedSearchProps = new Set(
  Object.keys({
    ref: true,
    placeholder: true,
    autoCapitalize: true,
    hideWhenScrolling: true,
    obscureBackground: true,
    hideNavigationBar: true,
    cancelButtonText: true,
    barTintColor: true,
    tintColor: true,
    textColor: true,
    placement: true,
    allowToolbarIntegration: true,
    inputType: true,
    onChange: true,
    onSearchButtonPress: true,
    onCancelButtonPress: true,
    onFocus: true,
    onBlur: true,
    autoFocus: true,
    disableBackButtonOverride: true,
    onClose: true,
    onOpen: true,
    hintTextColor: true,
    headerIconColor: true,
    shouldShowHintSearchIcon: true,
  } satisfies Record<keyof NonNullable<Options['headerSearchBarOptions']>, true>),
)
type ButtonItem = Extract<HeaderItem, { type: 'button' }>
type MenuItem = Extract<HeaderItem, { type: 'menu' }>
// the core hosts a button and a menu as one bar button, which takes either's names
const barButtonProps = Object.keys({
  type: true,
  label: true,
  disabled: true,
  selected: true,
  variant: true,
  tintColor: true,
  width: true,
  'aria-label': true,
  'aria-description': true,
  icon: true,
  sharesBackground: true,
  hidesSharedBackground: true,
  changesSelectionAsPrimaryAction: true,
  identifier: true,
  badge: true,
  labelStyle: true,
} satisfies Record<Exclude<keyof ButtonItem | keyof MenuItem, 'onClick' | 'menu'>, true>)
// compiled apps built before the aria rename still send these names
const ariaProps = ['accessibilityLabel', 'accessibilityHint']
const supportedButtonProps = new Set([
  ...barButtonProps,
  ...ariaProps,
  'onClick',
  'onPress',
])
const supportedMenuProps = new Set([...barButtonProps, ...ariaProps, 'menu'])
function headerImage(
  icon: MenuEntry['icon'],
  resolveImage: Parameters<typeof barImageSource>[1],
): BarImage | undefined {
  if (!icon) return
  const { name } = icon
  if (icon.type === 'sfSymbol') return name ? { type: 'symbol', name } : undefined
  const renderingMode = icon.renderingMode ?? (icon.tinted ? 'template' : 'original')
  if (icon.type === 'xcasset')
    return name ? { type: 'xcasset', name, renderingMode } : undefined
  if (icon.type === 'image')
    return barImageSource(icon.source, resolveImage, renderingMode)
  throw new Error('unsupported native header icon type: ' + icon.type)
}

// compiled apps built before the onClick rename still send onPress
type LegacyHeaderAction = { onClick?: () => void; onPress?: () => void }
const noHeaderAction = () => {}
function headerAction(item: LegacyHeaderAction): () => void {
  return item.onClick ?? item.onPress ?? noHeaderAction
}

// the UIMenu tree react-native-screens builds from react-navigation's header menu
// (useHeaderConfigProps); an action reports its path of child indexes
function menuItems(
  items: MenuEntry[],
  path: number[],
  resolveImage: Parameters<typeof barImageSource>[1],
  register: (path: number[], onClick: () => void) => void,
): MenuElement[] {
  return items.map((item, at) => {
    const here = [...path, at]
    if (item.type === 'submenu')
      return {
        title: item.label,
        subtitle: item.description,
        image: headerImage(item.icon, resolveImage),
        displayInline: item.inline,
        displayAsPalette: item.layout === 'palette',
        destructive: item.destructive,
        singleSelection:
          typeof item.multiselectable === 'boolean' ? !item.multiselectable : undefined,
        children: menuItems(item.items, here, resolveImage, register),
      }
    register(here, headerAction(item))
    return {
      title: item.label,
      subtitle: item.description,
      image: headerImage(item.icon, resolveImage),
      state: item.state,
      disabled: item.disabled,
      destructive: item.destructive,
      hidden: item.hidden,
      keepsMenuPresented: item.keepsMenuPresented,
      discoverabilityTitle: item.discoverabilityLabel,
    }
  })
}

type RouteValue = RecordValue<typeof STACK>['routes'][number]
type HeaderItemValue = RouteValue['header']['leftItems'][number]
type SheetEffect = NonNullable<
  NonNullable<RouteValue['sheet']>['backgroundEffects']
>[number]
const transparent = new Set(['transparentModal', 'containedTransparentModal'])
const nativePresentations = new Set([
  'card',
  'modal',
  'pageSheet',
  'fullScreenModal',
  'formSheet',
  'popover',
  'custom',
  'transparentModal',
  'containedModal',
  'containedTransparentModal',
])
const nativeAnimations = new Set<string>(nativeStackAnimations)
const defaultAnimations = new Set<string>(defaultStackAnimations)
const preferredTransitions = new Set(
  Object.keys({
    coverVertical: true,
    flipHorizontal: true,
    crossDissolve: true,
    partialCurl: true,
  } satisfies Record<Extract<Options['preferredTransition'], string>, true>),
)

function headerExtendsOverContent(options: Options) {
  return options.headerTransparent ?? options.headerLargeTitleEnabled ?? false
}

function headerInsetsContent(options: Options) {
  return (
    options.headerShown !== false &&
    !options.headerBackground &&
    !headerExtendsOverContent(options)
  )
}

function nativePresentation(
  { presentation: value, transitioningDelegate }: Options,
  afterModal = false,
): string {
  if (value === undefined) return afterModal ? 'modal' : 'card'
  if (!value) return 'card'
  if (value === 'sheet') return 'formSheet'
  if (value === 'custom' && transitioningDelegate === undefined) return 'modal'
  return nativePresentations.has(value) ? value : 'modal'
}

function usesSheet(presentation: string, options: Options, nativeDefaults: boolean) {
  return (
    presentation === 'formSheet' ||
    (nativeDefaults && (presentation === 'pageSheet' || presentation === 'modal')) ||
    (presentation === 'popover' &&
      !!options.popover &&
      (nativeDefaults
        ? Object.entries(options).some(
            ([key, value]) => key.startsWith('sheet') && value !== undefined,
          )
        : options.sheetAllowedDetents !== undefined ||
          options.sheetGrabberVisible !== undefined))
  )
}

type HeaderFrame = { width: number; height: number }

function HeaderView({
  descriptor,
  children,
  active,
  instance,
  measured,
}: {
  descriptor: Descriptor
  children: ReactNode
  active: boolean
  instance(value: PeachInstance | null): void
  measured(frame: HeaderFrame): void
}) {
  const [frame, setFrame] = useState({ x: 0, y: 0, height: 44 })
  const settled = useRef(false)
  return (
    <NativeSafeAreaProvider
      ref={instance}
      onNativeInsetsChange={({ nativeEvent }: NativeInsetsEvent) => {
        const height = nativeEvent.frameHeight > 0 ? nativeEvent.frameHeight : 44
        const apply = () =>
          setFrame((previous) =>
            previous.x === nativeEvent.frameX &&
            previous.y === nativeEvent.frameY &&
            previous.height === height
              ? previous
              : { x: nativeEvent.frameX, y: nativeEvent.frameY, height },
          )
        if (!settled.current) {
          settled.current = true
          runWithDiscreteEventPriority(apply, false)
          return
        }
        apply()
      }}
      style={{
        position: 'absolute',
        left: frame.x,
        top: frame.y,
        height: frame.height,
        pointerEvents: active ? 'auto' : 'none',
      }}
    >
      <Box
        rnStyle={{ height: frame.height, flexDirection: 'row', alignItems: 'center' }}
        focusInert={!active}
        onFrame={({ frame: boxFrame }) => measured(boxFrame)}
      >
        {descriptor.wrapHeader ? descriptor.wrapHeader(children) : children}
      </Box>
    </NativeSafeAreaProvider>
  )
}

type SearchCommand =
  | { name: 'focus' | 'blur' | 'clearText' | 'cancelSearch' }
  | { name: 'setText'; text: string }
  | { name: 'toggleCancelButton'; show: boolean }

function SearchHandle({
  search,
  send,
}: {
  search: HeaderSearchOptions<ColorValue>
  send(command: SearchCommand): void
}) {
  useImperativeHandle(
    search.ref,
    () => ({
      focus: () => send({ name: 'focus' }),
      blur: () => send({ name: 'blur' }),
      clearText: () => send({ name: 'clearText' }),
      cancelSearch: () => send({ name: 'cancelSearch' }),
      setText: (text) => send({ name: 'setText', text }),
      toggleCancelButton: (show) => send({ name: 'toggleCancelButton', show }),
    }),
    [send],
  )
  return null
}

function Route({
  descriptor,
  appearance,
  chrome,
  active,
  effectsActive,
  underTabBar,
  presentation,
  measured,
  instance,
  zoom,
}: {
  descriptor: Descriptor
  appearance: StackAppearance
  chrome: StackChrome
  active: boolean
  effectsActive: boolean
  underTabBar: boolean
  presentation: string
  measured(height: number): void
  instance: (value: PeachInstance | null) => void
  zoom: ZoomRegistration
}) {
  const zoomContext = useMemo(
    () => ({ key: descriptor.route.key, register: zoom.register }),
    [descriptor.route.key, zoom.register],
  )
  const provider = useRef<PeachInstance>(null)
  const content = useRef<PeachInstance>(null)
  const settledHeader = useRef(false)
  const { height: HeaderHeight, shown: HeaderShown, animation: HeaderAnimation } = chrome
  const parentHeaderShown = useContext(HeaderShown)
  const parentHeaderHeight = useContext(HeaderHeight) ?? 0
  const headerShown = descriptor.options.headerShown !== false
  const tracksHeaderHeight = headerShown && !descriptor.renderHeader
  const customHeader = headerShown ? descriptor.renderHeader?.() : null
  const [customHeaderHeight, setCustomHeaderHeight] = useState(0)
  const [headerHeight, setHeaderHeight] = useState(() => {
    if (!tracksHeaderHeight) return 0
    const metrics = __peachCall('deviceMetrics')
    return chrome.initialHeight({
      landscape: metrics.window.width > metrics.window.height,
      modalPresentation: presentation !== 'card',
      topInset: parentHeaderShown ? 0 : metrics.safeArea.top,
      scale: metrics.window.scale,
    })
  })
  const tabBarHeight = useContext(TabBarHeightContext)
  const resolvedHeight = headerShown
    ? descriptor.renderHeader
      ? customHeaderHeight
      : headerHeight
    : parentHeaderHeight
  const background = headerShown ? descriptor.options.headerBackground?.() : null
  const overContent = headerExtendsOverContent(descriptor.options)
  const headerOverlayStyle = {
    position: 'absolute',
    top: 0,
    left: 0,
    right: 0,
    zIndex: 1,
  }
  const customHeaderStyle = [
    { pointerEvents: 'box-none' },
    overContent ? headerOverlayStyle : undefined,
  ]
  const backgroundStyle = [
    { height: resolvedHeight, overflow: 'hidden' },
    overContent || descriptor.renderHeader ? headerOverlayStyle : undefined,
  ]
  const topInset = !descriptor.renderHeader && headerInsetsContent(descriptor.options)
  useLayoutEffect(() => {
    if (!topInset) return
    const host = provider.current!,
      child = content.current!,
      core = child.container.core
    const values = __peachCall('safeAreaValues', host.node)
    const remove = bindStyleValue(
      core,
      child.node,
      bindNumber('paddingTop', coreValue(core, BigInt(values.top))),
    )
    flushBindings(core)
    return remove
  }, [topInset])
  const Insets = chrome.insets ?? NoInsets
  const parentInsets = useContext(Insets)
  const insets = useMemo(
    () => (topInset && parentInsets ? { ...parentInsets, top: 0 } : parentInsets),
    [topInset, parentInsets],
  )
  const { colors } = appearance
  const contentStyle = flattenStyleObject<NonNullable<ViewStyle>>(
    descriptor.options.contentStyle,
  )
  const requested = descriptor.options.inactive ?? 'pause'
  const inactive =
    requested === 'unmount' && descriptor.hasNestedLayout ? 'pause' : requested
  const children = (
    <UIKitRouteActivity
      inactive={inactive}
      active={effectsActive}
      fill={descriptor.options.sheetAllowedDetents !== 'fitToContents'}
    >
      <Insets value={insets}>
        <HeaderHeight value={resolvedHeight}>
          <TabBarHeightContext value={underTabBar ? tabBarHeight : 0}>
            <NativeZoomContext value={zoomContext}>
              {descriptor.render()}
            </NativeZoomContext>
          </TabBarHeightContext>
        </HeaderHeight>
      </Insets>
    </UIKitRouteActivity>
  )
  return (
    <NativeSafeAreaProvider
      preserveChildHitTesting
      onNativeInsetsChange={
        tracksHeaderHeight
          ? ({ nativeEvent }: NativeInsetsEvent) => {
              if (!settledHeader.current) {
                settledHeader.current = true
                runWithDiscreteEventPriority(
                  () => setHeaderHeight(nativeEvent.insetTop),
                  false,
                )
                return
              }
              setHeaderHeight(nativeEvent.insetTop)
            }
          : undefined
      }
      ref={(value) => {
        provider.current = value
        instance(value)
      }}
      style={{
        position: 'absolute',
        top: 0,
        right: 0,
        bottom: 0,
        left: 0,
        pointerEvents: active ? 'auto' : 'none',
        backgroundColor:
          contentStyle?.backgroundColor !== undefined ||
          transparent.has(presentation) ||
          presentation === 'formSheet'
            ? undefined
            : colors.background,
      }}
    >
      {descriptor.renderNativeHandle && (
        <UIKitRouteHost value={provider}>
          {descriptor.renderNativeHandle()}
        </UIKitRouteHost>
      )}
      {background != null && (
        <Box rnStyle={backgroundStyle}>
          {descriptor.wrapHeader ? descriptor.wrapHeader(background) : background}
        </Box>
      )}
      {customHeader != null && (
        <Box
          rnStyle={customHeaderStyle}
          focusInert={!active}
          onFrame={({ frame }) => setCustomHeaderHeight(frame.height)}
        >
          {descriptor.wrapHeader ? descriptor.wrapHeader(customHeader) : customHeader}
        </Box>
      )}
      <Box
        ref={content}
        focusInert={!active}
        rnStyle={[
          {
            flex:
              descriptor.options.sheetAllowedDetents === 'fitToContents' ? undefined : 1,
            paddingTop: topInset ? undefined : 0,
          },
          contentStyle,
        ]}
        onFrame={
          descriptor.options.sheetAllowedDetents === 'fitToContents'
            ? ({ frame }) => measured(frame.height)
            : undefined
        }
      >
        <HeaderShown value={headerShown || parentHeaderShown}>
          {HeaderAnimation ? (
            <HeaderAnimation height={resolvedHeight}>{children}</HeaderAnimation>
          ) : (
            children
          )}
        </HeaderShown>
      </Box>
    </NativeSafeAreaProvider>
  )
}

export function UIKitStack({
  style = { flex: 1 },
  host,
  state,
  descriptors,
  appearance,
  chrome,
  dismiss,
  onTransition,
  onGestureCancel,
  onDetentChange,
}: Props) {
  const { colors, fonts, foreground, largeTitleClassName, userInterfaceStyle } =
    appearance
  const { processColor, resolveImage } = useContext(BarAppearanceContext)
  const [zoomRevision, setZoomRevision] = useState(0)
  const [zoom] = useState(() => {
    const specs = new Map<string, ZoomSpec>()
    return {
      specs,
      register(key: string, spec: ZoomSpec) {
        if (specs.has(key)) throw new Error('a route can enable only one zoom transition')
        specs.set(key, spec)
        setZoomRevision((value) => value + 1)
        return () => {
          specs.delete(key)
          setZoomRevision((value) => value + 1)
        }
      },
    }
  })
  const container = useRef<{
    send(record: ContainerRecord): void
  }>(null)
  const routes = useRef(new Map<string, PeachInstance>())
  const searchCommandSequence = useRef(0)
  const headerActions = useRef(new Map<string, () => void>())
  const headerViews = useRef(new Map<string, PeachInstance>())
  const [appearingKey, setAppearingKey] = useState<string>()
  // the route a push covers keeps running until the push ends: pausing it as the
  // push starts tore down its native views while it was still sliding out.
  const [covering, setCovering] = useState<{ top: string; leaving?: string }>({
    top: state.routes[state.index].key,
  })
  const [frameRevision, setFrameRevision] = useState(0)
  const [{ frames, measure }] = useState(() => {
    // a route key or header slot can outlive its native view
    const frames = new WeakMap<PeachInstance, HeaderFrame>()
    return {
      frames,
      measure(view: PeachInstance | undefined, height: number, width = 0) {
        if (!view) return
        const previous = frames.get(view)
        if (previous?.height === height && previous.width === width) return
        frames.set(view, { width, height })
        setFrameRevision((value) => value + 1)
      },
    }
  })
  const [screens, setScreens] = useState({
    source: descriptors,
    routes: state.routes,
    retained: descriptors,
  })
  if (screens.source !== descriptors) {
    const retained = { ...screens.retained, ...descriptors }
    // canceled preparations never joined the stack, so uikit won't retire them.
    for (const key in screens.source) {
      if (!(key in descriptors) && !screens.routes.some((route) => route.key === key))
        delete retained[key]
    }
    setScreens({ source: descriptors, routes: state.routes, retained })
  }
  const previousRouteOrderRef = useRef<{ top: string; buried: Set<string> }>({
    top: state.routes[state.index].key,
    buried: new Set(state.routes.slice(0, state.index).map((route) => route.key)),
  })
  useEffect(() => {
    const top = state.routes[state.index].key
    const buried = new Set(state.routes.slice(0, state.index).map((route) => route.key))
    const previous = previousRouteOrderRef.current
    previousRouteOrderRef.current = { top, buried }
    if (previous.top !== top) return
    const pruned: string[] = []
    for (const key of previous.buried) {
      if (!(key in descriptors)) pruned.push(key)
    }
    if (pruned.length === 0) return
    startTransition(() => {
      setScreens((current) => {
        if (!pruned.some((key) => key in current.retained)) return current
        const retained = { ...current.retained }
        for (const key of pruned) delete retained[key]
        return { ...current, retained }
      })
    })
  }, [descriptors, state])
  const presentations = useMemo(() => {
    // react navigation defaults an unspecified presentation above a modal to modal.
    const resolved: string[] = []
    let afterModal = false
    for (let index = 0; index < state.routes.length; index++) {
      const { key } = state.routes[index]
      const active = index <= state.index
      const presentation = nativePresentation(
        descriptors[key].options,
        active && afterModal,
      )
      if (active && presentation !== 'card') afterModal = true
      resolved.push(index === 0 ? 'card' : presentation)
    }
    return resolved
  }, [descriptors, state])
  const headers = useMemo(
    () =>
      Object.fromEntries(
        Object.entries(screens.retained).map(([key, descriptor]) => {
          const { options } = descriptor
          const props = {
            tintColor: options.headerTintColor ?? colors.primary,
            canGoBack: descriptor.canGoBack(),
          }
          const title =
            typeof options.headerTitle === 'function'
              ? options.headerTitle({
                  children: options.title ?? descriptor.route.name,
                  tintColor: props.tintColor,
                })
              : null
          const left: StackHeaderItem[] = options.unstable_headerLeftItems?.(props) ?? [
            {
              type: 'custom',
              element: options.headerLeft?.(props),
              hidesSharedBackground: options.headerLeftBackgroundVisible === false,
            },
          ]
          const right: StackHeaderItem[] = options.unstable_headerRightItems?.(props) ?? [
            {
              type: 'custom',
              element: options.headerRight?.(props),
              hidesSharedBackground: options.headerRightBackgroundVisible === false,
            },
          ]
          const views = new Map<string, ReactNode>()
          if (title != null) views.set(JSON.stringify([key, 'title']), title)
          for (const [side, items] of [
            ['left', left],
            ['right', right],
          ] as const) {
            items.forEach((item, index) => {
              if (item.type === 'custom' && item.element != null)
                views.set(JSON.stringify([key, side, index]), item.element)
            })
          }
          return [key, { left, right, views }] as const
        }),
      ),
    [screens.retained, colors.primary],
  )
  const onEvent = ({ event, payload }: ContainerEvent) => {
    const key = String(payload.key)
    const closing = payload.closing === true
    const index = state.routes.findIndex((route) => route.key === key)
    if (event === 'search') {
      const search = descriptors[key]?.options.headerSearchBarOptions
      dispatchHeaderSearch(search, payload.event, payload.text)
    } else if (event === 'headerAction')
      headerActions.current.get(
        JSON.stringify([
          key,
          payload.side,
          payload.index,
          ...(Array.isArray(payload.path) ? payload.path : []),
        ]),
      )?.()
    else if (event === 'retired' && index < 0)
      startTransition(() => {
        setScreens((previous) => {
          if (!(key in previous.retained)) return previous
          const retained = { ...previous.retained }
          delete retained[key]
          return { ...previous, retained }
        })
      })
    else if (
      index >= 0 &&
      index < state.index &&
      (event === 'dismissed' ||
        (event === 'dismissRequested' &&
          payload.source === state.routes[state.index].key))
    )
      dismiss(state.index - index, event === 'dismissed')
    else if (event === 'transitionStart' || event === 'transitionEnd') {
      if (event === 'transitionStart' && closing) {
        const closingRoute = routes.current.get(key)
        const routeContainer = closingRoute?.container
        const focusedNode = routeContainer?.core.focused?.(routeContainer.surface).node
        const focused = focusedNode ? routeContainer?.nodes.get(focusedNode) : undefined
        for (
          let node = focused;
          node;
          node = node.parent ? routeContainer?.nodes.get(node.parent.node) : undefined
        ) {
          if (node === closingRoute) {
            focused?.blur()
            break
          }
        }
      }
      // uikit drives the animation with the mounted route views. resuming effects
      // synchronously here makes the first frame pay for the whole react subtree.
      startTransition(() => {
        if (!closing && event === 'transitionStart' && index >= 0 && index < state.index)
          setAppearingKey(key)
        else if (
          event === 'transitionEnd' &&
          (closing || key === state.routes[state.index].key)
        )
          setAppearingKey((value) => (value === key ? undefined : value))
        if (event === 'transitionEnd' && closing)
          setCovering((value) => (value.leaving === key ? { top: value.top } : value))
      })
      onTransition?.(event, key, closing)
    } else if (event === 'gestureCancel') {
      startTransition(() => setAppearingKey(undefined))
      onGestureCancel?.(key)
    } else if (event === 'sheetDetentChange') onDetentChange?.(key, Number(payload.index))
  }
  useLayoutEffect(() => {
    const color = (value: unknown) => {
      const result = processColor(value)
      if (result == null) throw new Error('native stack requires a valid header color')
      return result
    }
    const actions = new Map<string, () => void>()
    // react-navigation's header badge defaults (useHeaderConfigProps) as RNSBarButtonItem reads them
    const badge = (value: HeaderBadge<ColorValue>) => {
      const background = value.style?.backgroundColor ?? colors.notification
      return {
        value: String(value.value),
        backgroundColor: color(background),
        color: color(value.style?.color ?? foreground(background)),
        fontFamily: value.style?.fontFamily,
        fontSize: value.style?.fontSize,
        fontWeight: value.style?.fontWeight ?? fonts.regular.fontWeight,
      }
    }
    // a measured custom view; uikit can retain the zero-height container from
    // an unmeasured one
    const customHeader = (key: string) => {
      const view = headerViews.current.get(key)
      const frame = view && frames.get(view)
      return (
        view && frame && { node: view.node, width: frame.width, height: frame.height }
      )
    }
    const headerItems = (items: StackHeaderItem[], key: string, side: string) => {
      const result = items.flatMap((item, index): HeaderItemValue[] => {
        const at = (...path: number[]) => JSON.stringify([key, side, index, ...path])
        if (item.type === 'spacing')
          return [{ type: 'spacing', index, spacing: item.spacing }]
        if (item.type === 'picker')
          return [
            {
              type: 'picker',
              index,
              selectedIndex: item.selectedIndex,
              choices: item.items.map(({ label, icon, disabled }, choice) => {
                actions.set(at(choice), headerAction(item.items[choice]))
                return { label, disabled, image: headerImage(icon, resolveImage) }
              }),
            },
          ]
        if (item.type === 'custom') {
          const view = customHeader(at())
          const hidesSharedBackground = item.hidesSharedBackground
          return view ? [{ type: 'custom', index, hidesSharedBackground, ...view }] : []
        }
        const supported = item.type === 'menu' ? supportedMenuProps : supportedButtonProps
        let accessibilityLabel = item['aria-label']
        let accessibilityHint = item['aria-description']
        for (const [name, value] of Object.entries(item)) {
          if (value !== undefined && !supported.has(name))
            throw new Error(
              `native stack header ${item.type} prop ${name} has no core host`,
            )
          if (
            name === 'accessibilityLabel' &&
            typeof value === 'string' &&
            accessibilityLabel === undefined
          )
            accessibilityLabel = value
          if (
            name === 'accessibilityHint' &&
            typeof value === 'string' &&
            accessibilityHint === undefined
          )
            accessibilityHint = value
        }
        const authoredLabelStyle = flattenStyleObject<
          Omit<NonNullable<TextStyle>, 'fontWeight'> & { fontWeight?: string | number }
        >(item.labelStyle)
        // react-navigation's item title font starts from fonts.regular (useHeaderConfigProps)
        const labelStyle =
          chrome.nativeDefaults === true
            ? authoredLabelStyle
            : { fontWeight: fonts.regular.fontWeight, ...authoredLabelStyle }
        const button = {
          ...item,
          index,
          accessibilityLabel,
          accessibilityHint,
          tintColor: optionalColor(item.tintColor),
          image: headerImage(item.icon, resolveImage),
          badge: item.badge && badge(item.badge),
          labelStyle: labelStyle && {
            ...labelStyle,
            color: optionalColor(labelStyle.color),
          },
        }
        if (item.type === 'button') {
          actions.set(at(), headerAction(item))
          return [{ ...button, type: 'button' }]
        }
        const menu = {
          title: item.menu.title ?? '',
          singleSelection:
            typeof item.menu.multiselectable === 'boolean'
              ? !item.menu.multiselectable
              : undefined,
          displayAsPalette: item.menu.layout === 'palette',
          children: menuItems(item.menu.items, [], resolveImage, (path, onClick) =>
            actions.set(at(...path), onClick),
          ),
        }
        return [{ ...button, type: 'menu', menu }]
      })
      return side === 'right' ? result.reverse() : result
    }
    const searchBar = (search: Options['headerSearchBarOptions']) => {
      if (!search) return
      for (const [name, value] of Object.entries(search))
        if (value !== undefined && !supportedSearchProps.has(name))
          throw new Error(`native stack search bar prop ${name} has no core host`)
      return {
        ...search,
        barTintColor: optionalColor(search.barTintColor),
        tintColor: optionalColor(search.tintColor),
        textColor: optionalColor(search.textColor),
      }
    }
    const optionalColor = (value: unknown) =>
      value === undefined ? undefined : color(value)
    const stackRoutes = state.routes
      .slice(0, state.index + 1)
      .map((route, index): RouteValue => {
        const { options } = descriptors[route.key]
        for (const [key, value] of Object.entries(options))
          if (value !== undefined && !supportedOptions.has(key))
            throw new Error(`native stack option ${key} has no core host`)
        const verticalGesture = options.gestureDirection === 'vertical'
        const requestedAnimation =
          options.animation ?? (verticalGesture ? 'slide_from_bottom' : 'default')
        const animation = defaultAnimations.has(requestedAnimation)
          ? 'default'
          : requestedAnimation
        if (!nativeAnimations.has(animation))
          throw new Error(`native stack animation ${options.animation} has no core host`)
        const preferredTransition = options.preferredTransition
        const preset =
          typeof preferredTransition === 'string' ? preferredTransition : undefined
        if (preset !== undefined && !preferredTransitions.has(preset))
          throw new Error(`unknown UIKit transition ${preset}`)
        let routeZoom: ZoomSpec | undefined
        if (
          preferredTransition !== undefined &&
          typeof preferredTransition !== 'string'
        ) {
          if (
            typeof preferredTransition !== 'object' ||
            preferredTransition?.type !== 'zoom'
          )
            throw new Error('A UIKit zoom transition needs a source')
          const { sourceIdentifier, sourceBarButtonItemIdentifier } = preferredTransition
          if (
            typeof sourceIdentifier === 'string' &&
            sourceIdentifier &&
            sourceBarButtonItemIdentifier === undefined
          ) {
            routeZoom = { zoomTransitionSourceIdentifier: sourceIdentifier }
          } else if (
            typeof sourceBarButtonItemIdentifier === 'string' &&
            sourceBarButtonItemIdentifier &&
            sourceIdentifier === undefined
          ) {
            routeZoom = { sourceBarButtonItemIdentifier }
          } else
            throw new Error('A UIKit zoom transition needs exactly one source identifier')
        }
        const titleStyle = flattenStyleObject<NonNullable<TextStyle>>(
          options.headerTitleStyle,
        )
        const largeTitleStyle = flattenStyleObject<
          Pick<TextStyle, 'fontFamily' | 'fontSize' | 'color'> & {
            fontWeight?: string | number
          }
        >(options.headerLargeTitleStyle)
        const backTitleStyle = flattenStyleObject<NonNullable<TextStyle>>(
          options.headerBackTitleStyle,
        )
        const headerBackgroundColor = flattenStyleObject<NonNullable<ViewStyle>>(
          options.headerStyle,
        )?.backgroundColor
        const largeBackgroundColor = flattenStyleObject<NonNullable<ViewStyle>>(
          options.headerLargeStyle,
        )?.backgroundColor
        for (const [name, value] of Object.entries(titleStyle ?? {}))
          if (
            value !== undefined &&
            name !== 'fontSize' &&
            name !== 'fontFamily' &&
            name !== 'fontWeight' &&
            name !== 'color'
          )
            throw new Error(`native stack title style ${name} has no core host`)
        const nativeDefaults = chrome.nativeDefaults === true
        // react navigation clears the bar of a large title, which a filled one covers, and
        // leaves a clear bar's title to the system (useHeaderConfigProps)
        const barColor =
          headerBackgroundColor ??
          (nativeDefaults
            ? undefined
            : options.headerBackground ||
                options.headerTransparent ||
                options.headerLargeTitleEnabled
              ? 'transparent'
              : colors.card)
        const titleColor =
          titleStyle?.color ??
          options.headerTintColor ??
          (nativeDefaults || barColor === 'transparent' ? undefined : colors.text)
        const header = headers[route.key]
        const presentationStyle = presentations[index]
        const transitioningDelegate = options.transitioningDelegate
        if (
          transitioningDelegate !== undefined &&
          (typeof transitioningDelegate !== 'string' ||
            !transitioningDelegate.trim() ||
            (presentationStyle !== 'card' &&
              presentationStyle !== 'custom' &&
              presentationStyle !== 'popover'))
        )
          throw new Error(
            'A UIKit transition delegate requires a registered name and a card, custom or popover presentation',
          )
        const popover = presentationStyle === 'popover' ? options.popover : undefined
        if (presentationStyle === 'popover') {
          const viewSource = popover?.sourceIdentifier
          const barSource = popover?.sourceBarButtonItemIdentifier
          if (
            (viewSource === undefined && (typeof barSource !== 'string' || !barSource)) ||
            (viewSource !== undefined &&
              (typeof viewSource !== 'string' || !viewSource || barSource !== undefined))
          )
            throw new Error('A UIKit popover needs exactly one source identifier')
        }
        const view = routes.current.get(route.key)!
        const sheet = usesSheet(presentationStyle, options, nativeDefaults)
          ? chrome.resolveSheet(options, frames.get(view)?.height ?? 0)
          : null
        const detentCount = sheet?.detents?.length ?? 1
        const selectedDetent = sheet
          ? options.sheetSelectedDetentIndex === 'last'
            ? detentCount - 1
            : options.sheetSelectedDetentIndex
          : undefined
        if (
          sheet &&
          selectedDetent !== undefined &&
          (!Number.isInteger(selectedDetent) ||
            selectedDetent < 0 ||
            selectedDetent >= detentCount)
        )
          throw new Error('The selected sheet detent is outside sheetAllowedDetents')
        const effects =
          sheet && options.sheetBackgroundEffect
            ? Object.entries(options.sheetBackgroundEffect).flatMap(
                ([key, effect]): SheetEffect[] => {
                  const detent = Number(key)
                  if (
                    String(detent) !== key ||
                    !Number.isInteger(detent) ||
                    detent < 0 ||
                    detent >= detentCount
                  )
                    throw new Error(
                      'The sheet background effect is outside sheetAllowedDetents',
                    )
                  if (effect === undefined) return []
                  if (typeof effect === 'string') return [{ detent, blur: effect }]
                  if (effect?.type !== 'glass')
                    throw new Error('The sheet needs a UIKit blur or glass effect')
                  return [
                    {
                      detent,
                      glassStyle: effect.style,
                      tintColor: optionalColor(effect.tintColor),
                      interactive: effect.isInteractive,
                    },
                  ]
                },
              )
            : undefined
        const titleView = customHeader(JSON.stringify([route.key, 'title']))
        return {
          key: route.key,
          name: globalThis.__oneInternalReactCommit ? route.name : undefined,
          node: view.node,
          title:
            typeof options.headerTitle === 'string'
              ? options.headerTitle
              : (options.title ?? route.name),
          subtitle: options.headerSubtitle,
          headerHidden:
            options.headerShown === false || !!descriptors[route.key].renderHeader,
          headerInsetsContent:
            !descriptors[route.key].renderHeader && headerInsetsContent(options),
          searchBar: searchBar(options.headerSearchBarOptions),
          header: {
            nativeDefaults,
            transparent: nativeDefaults
              ? options.headerBackground
                ? true
                : options.headerTransparent
              : headerExtendsOverContent(options) ||
                options.headerLargeTitleEnabled === true ||
                !!options.headerBackground,
            blurEffect: options.headerBlurEffect ?? (nativeDefaults ? undefined : 'none'),
            shadowVisible:
              options.headerShadowVisible ??
              (options.headerBackground ? false : nativeDefaults ? undefined : true),
            backTitle: options.headerBackTitle,
            backIcon: barImageSource(options.headerBackIcon?.source, resolveImage),
            backTitleStyle,
            backVisible: options.headerBackVisible,
            backMenuEnabled: options.headerBackButtonMenuEnabled,
            backButtonDisplayMode: options.headerBackButtonDisplayMode,
            navigationItemStyle: options.headerNavigationItemStyle,
            minimizationBehavior: options.headerMinimizationBehavior,
            restorationBehavior: options.headerRestorationBehavior,
            safeAreaAdjustment: options.safeAreaAdjustment,
            titleView: titleView && { type: 'custom', index: 0, ...titleView },
            titleStyle:
              titleStyle || titleColor !== undefined
                ? {
                    fontFamily: titleStyle?.fontFamily,
                    fontSize: titleStyle?.fontSize ?? (nativeDefaults ? undefined : 17),
                    fontWeight:
                      titleStyle?.fontWeight ??
                      (nativeDefaults ? undefined : fonts.bold.fontWeight),
                    color: optionalColor(titleColor),
                  }
                : undefined,
            largeTitleEnabled:
              options.headerLargeTitleEnabled ?? (nativeDefaults ? undefined : false),
            largeTitleStyle:
              largeTitleStyle || (options.headerLargeTitleEnabled && largeTitleClassName)
                ? {
                    ...largeTitleStyle,
                    color: optionalColor(largeTitleStyle?.color),
                    className:
                      options.headerLargeTitleEnabled && largeTitleClassName
                        ? largeTitleClassName
                        : undefined,
                  }
                : undefined,
            largeBackgroundColor: optionalColor(largeBackgroundColor),
            largeTitleShadowVisible:
              options.headerLargeTitleShadowVisible ??
              (nativeDefaults ? undefined : true),
            leftItems: headerItems(header.left, route.key, 'left'),
            rightItems: headerItems(header.right, route.key, 'right'),
          },
          presentation: presentationStyle,
          preferredTransition: preset,
          transitioningDelegate,
          adaptivePresentation: popover ? options.adaptivePresentation : undefined,
          animation: preferredTransition && animation !== 'none' ? 'default' : animation,
          animationDuration: options.animationDuration,
          replaceWithPop: options.animationTypeForReplace === 'pop',
          gestureEnabled: options.gestureEnabled,
          hidesBottomBarWhenPushed: options.hidesBottomBarWhenPushed,
          keyboardHandlingEnabled: options.keyboardHandlingEnabled,
          verticalGesture,
          fullScreenGestureEnabled:
            options.fullScreenGestureEnabled ?? (verticalGesture || undefined),
          fullScreenGestureShadowEnabled: options.fullScreenGestureShadowEnabled,
          animationMatchesGesture: options.animationMatchesGesture ?? verticalGesture,
          gestureResponseDistance: options.gestureResponseDistance,
          scrollEdgeEffects: options.scrollEdgeEffects,
          windowTraits: {
            statusBarStyle: options.statusBarStyle,
            statusBarHidden: options.statusBarHidden,
            statusBarAnimation:
              options.statusBarAnimation ??
              (options.statusBarHidden !== undefined ? 'fade' : undefined),
            autoHideHomeIndicator: options.autoHideHomeIndicator,
            orientation: options.orientation,
          },
          guardsRemoval: descriptors[route.key].guardsRemoval,
          sheet: sheet && {
            ...sheet,
            selected: selectedDetent,
            preferredWidth:
              options.sheetPreferredContentSizeWidth ?? (nativeDefaults ? undefined : 0),
            widthFollowsPreferredContentSizeWhenEdgeAttached:
              options.sheetWidthFollowsPreferredContentSizeWhenEdgeAttached,
            prefersPageSizing:
              options.sheetPrefersPageSizing ?? (nativeDefaults ? undefined : false),
            sourceIdentifier: options.sheetSourceIdentifier,
            backgroundEffects: effects,
            edgeAttached:
              options.sheetPrefersEdgeAttachedInCompactHeight ??
              (nativeDefaults ? undefined : false),
            placement: options.sheetPlacement,
          },
          popover,
          zoom: zoom.specs.get(route.key) ?? routeZoom,
          colors: {
            tint:
              options.headerTintColor === undefined && nativeDefaults
                ? undefined
                : color(options.headerTintColor ?? colors.primary),
            title: nativeDefaults
              ? undefined
              : color(options.headerTintColor ?? colors.text),
            background: barColor === undefined ? undefined : color(barColor),
            backgroundExplicit: headerBackgroundColor !== undefined,
          },
        }
      })
    headerActions.current = actions
    container.current!.send(
      new ContainerRecord(ContainerKind.stack).write(STACK, {
        routes: stackRoutes,
        userInterfaceStyle,
      }),
    )
  }, [
    state,
    descriptors,
    chrome,
    foreground,
    processColor,
    resolveImage,
    colors,
    fonts,
    largeTitleClassName,
    userInterfaceStyle,
    frames,
    frameRevision,
    headers,
    presentations,
    zoom,
    zoomRevision,
  ])
  const activeKey = state.routes[state.index].key
  const positions = new Map(state.routes.map(({ key }, index) => [key, index]))
  // uikit keeps the tab bar off a screen that hides it or is presented, and off all above it
  const aboveTabBar = state.routes.findIndex(
    ({ key }, index) =>
      descriptors[key].options.hidesBottomBarWhenPushed ||
      presentations[index] !== 'card',
  )
  const firstAboveTabBar = aboveTabBar < 0 ? state.routes.length : aboveTabBar
  if (covering.top !== activeKey) {
    const previous = positions.get(covering.top)
    setCovering({
      top: activeKey,
      leaving:
        previous !== undefined && previous < state.index ? covering.top : undefined,
    })
  }
  const leavingKey =
    covering.leaving !== undefined &&
    (positions.get(covering.leaving) ?? state.index) < state.index
      ? covering.leaving
      : undefined
  if (
    appearingKey !== undefined &&
    (appearingKey === activeKey || !positions.has(appearingKey))
  )
    setAppearingKey(undefined)
  const activeAppearingKey =
    appearingKey !== undefined &&
    appearingKey !== activeKey &&
    positions.has(appearingKey)
      ? appearingKey
      : undefined
  const interactiveKeys = useMemo(() => {
    const keys = new Set([activeKey])
    if (activeAppearingKey) keys.add(activeAppearingKey)
    for (let index = state.index; index > 0; index--) {
      const { options } = descriptors[state.routes[index].key]
      const presentation = presentations[index]
      const undimmed = options.sheetLargestUndimmedDetentIndex
      const allowsSheetPassthrough =
        (undimmed === 'last' || (typeof undimmed === 'number' && undimmed >= 0)) &&
        usesSheet(presentation, options, chrome.nativeDefaults === true)
      const allowsPopoverPassthrough =
        presentation === 'popover' && options.popover?.passthroughViewIdentifiers?.length
      if (!allowsSheetPassthrough && !allowsPopoverPassthrough) break
      // uikit handles the current detent and the presented view's hit region.
      keys.add(state.routes[index - 1].key)
    }
    return keys
  }, [
    activeAppearingKey,
    activeKey,
    chrome.nativeDefaults,
    descriptors,
    presentations,
    state,
  ])
  const headerChildren = useMemo(() => {
    const nodes: ReactNode[] = []
    for (const [key, descriptor] of Object.entries(screens.retained)) {
      headers[key].views.forEach((children, id) => {
        nodes.push(
          <HeaderView
            key={id}
            descriptor={descriptor}
            active={interactiveKeys.has(key)}
            instance={(value) => {
              if (value) headerViews.current.set(id, value)
              else headerViews.current.delete(id)
            }}
            measured={({ width, height }) =>
              measure(headerViews.current.get(id), height, width)
            }
          >
            {children}
          </HeaderView>,
        )
      })
    }
    return nodes
  }, [headers, interactiveKeys, measure, screens.retained])
  return (
    <NativeContainer
      ref={host}
      controller={container}
      kind="stack"
      style={style}
      onEvent={onEvent}
    >
      {Object.entries(descriptors).map(([key, descriptor]) => {
        if (key !== state.routes[state.index].key) return null
        const search = descriptor.options.headerSearchBarOptions
        return (
          search?.ref && (
            <SearchHandle
              key={key}
              search={search}
              send={(command) => {
                const target = container.current
                if (!target) return
                target.send(
                  new ContainerRecord(ContainerKind.stack).write(STACK, {
                    searchCommand: {
                      key,
                      sequence: ++searchCommandSequence.current,
                      name: command.name,
                      text: 'text' in command ? command.text : undefined,
                      show: 'show' in command ? command.show : undefined,
                    },
                    routes: [],
                  }),
                )
              }}
            />
          )
        )
      })}
      {Object.entries(screens.retained).map(([key, descriptor]) => {
        const index = positions.get(key)
        const next = index === undefined ? undefined : presentations[index + 1]
        // unlike react-navigation, the screen under the top pauses too, once the push
        // covering it ends, and it resumes as soon as a back swipe starts revealing it.
        const effectsActive =
          key === activeAppearingKey ||
          key === leavingKey ||
          index === undefined ||
          index >= state.index ||
          (next !== undefined &&
            (transparent.has(next) ||
              next === 'formSheet' ||
              next === 'pageSheet' ||
              next === 'popover' ||
              next === 'modal'))
        return (
          <Route
            key={key}
            zoom={zoom}
            descriptor={descriptor}
            appearance={appearance}
            chrome={chrome}
            active={interactiveKeys.has(key)}
            effectsActive={effectsActive}
            underTabBar={
              !descriptor.options.hidesBottomBarWhenPushed &&
              (index === undefined || index < firstAboveTabBar)
            }
            presentation={
              index === undefined
                ? nativePresentation(descriptor.options)
                : presentations[index]
            }
            measured={(height) => measure(routes.current.get(key), height)}
            instance={(value) => {
              if (value) routes.current.set(key, value)
              else routes.current.delete(key)
            }}
          />
        )
      })}
      {headerChildren}
    </NativeContainer>
  )
}
