import {
  textInputChangeEvent,
  type TextInputChangeEvent,
} from '../platform/universal/TextInput/textInputTypes'
import type {
  ColorValue,
  StyleProp,
  TextStyle,
  ViewStyle,
} from '../style/nativeStyleTypes'
import type { InactiveMode } from './inactive'
import type { ReactNode, RefObject } from 'react'

export type BarImageURISource = {
  readonly uri?: string | undefined
  readonly width?: number | undefined
  readonly height?: number | undefined
  readonly scale?: number | undefined
}

export type BarImageSource =
  | string
  | number
  | BarImageURISource
  | readonly BarImageURISource[]

type HeaderContext<Color> = { tintColor: Color; canGoBack: boolean }
type HeaderIcon = {
  type: string
  name?: string
  source?: BarImageSource
  renderingMode?: 'template' | 'original' | 'monochrome' | 'multicolor'
  tinted?: boolean
}
export interface HeaderBadge<Color = ColorValue> {
  value: string | number
  style?: {
    color?: Color
    backgroundColor?: Color
    fontFamily?: string
    fontSize?: number
    fontWeight?: string
  }
}

type HeaderItemBase<Color, Text> = {
  label: string
  disabled?: boolean
  variant?: string
  tintColor?: Color
  width?: number
  'aria-label'?: string
  'aria-description'?: string
  icon?: HeaderIcon
  sharesBackground?: boolean
  hidesSharedBackground?: boolean
  identifier?: string
  badge?: HeaderBadge<Color>
  labelStyle?: StyleProp<Omit<Text, 'fontWeight'> & { fontWeight?: string | number }>
}

type MenuOptions = {
  title?: string
  layout?: string
  multiselectable?: boolean
  items: MenuEntry[]
}

export type MenuEntry = {
  label: string
  description?: string
  icon?: HeaderIcon
  destructive?: boolean
} & (
  | {
      type: 'submenu'
      inline?: boolean
      layout?: string
      multiselectable?: boolean
      items: MenuEntry[]
    }
  | {
      type: 'action'
      onClick(): void
      state?: string
      disabled?: boolean
      hidden?: boolean
      keepsMenuPresented?: boolean
      discoverabilityLabel?: string
    }
)

export type HeaderItem<Color = ColorValue, Text = TextStyle<Color>> =
  | (HeaderItemBase<Color, Text> & {
      type: 'button'
      selected?: boolean
      onClick(): void
    })
  | (HeaderItemBase<Color, Text> & {
      type: 'menu'
      changesSelectionAsPrimaryAction?: boolean
      menu: MenuOptions
    })
  | {
      type: 'picker'
      identifier: string
      selectedIndex: number
      items: {
        label: string
        icon?: HeaderIcon
        disabled?: boolean
        onClick(): void
      }[]
    }
  | { type: 'spacing'; spacing: number }
  | { type: 'custom'; element: ReactNode; hidesSharedBackground?: boolean }

type HeaderSearchCommands = {
  focus(): void
  blur(): void
  clearText(): void
  setText(text: string): void
  cancelSearch(): void
  toggleCancelButton(show: boolean): void
}

type SearchEvent = { nativeEvent: { text: string } }
type SearchLifecycleEvent = { nativeEvent: object }

export type HeaderSearchOptions<Color = ColorValue> = {
  ref?: RefObject<HeaderSearchCommands | null>
  placeholder?: string
  autoCapitalize?: 'systemDefault' | 'none' | 'words' | 'sentences' | 'characters'
  hideWhenScrolling?: boolean
  obscureBackground?: boolean
  hideNavigationBar?: boolean
  cancelButtonText?: string
  barTintColor?: Color
  tintColor?: Color
  textColor?: Color
  placement?:
    | 'automatic'
    | 'stacked'
    | 'inline'
    | 'integrated'
    | 'integratedButton'
    | 'integratedCentered'
  allowToolbarIntegration?: boolean
  inputType?: 'text' | 'phone' | 'number' | 'email'
  onBlur?(event: SearchLifecycleEvent): void
  onCancelButtonPress?(event: SearchLifecycleEvent): void
  onChange?(event: TextInputChangeEvent): void
  onFocus?(event: SearchLifecycleEvent): void
  onSearchButtonPress?(event: SearchEvent): void
  autoFocus?: boolean
  disableBackButtonOverride?: boolean
  onClose?: () => void
  onOpen?: () => void
  hintTextColor?: Color
  headerIconColor?: Color
  shouldShowHintSearchIcon?: boolean
}

export function dispatchHeaderSearch<Color>(
  search: HeaderSearchOptions<Color> | undefined,
  event: unknown,
  text: unknown,
) {
  if (!search || typeof event !== 'string') return
  const value = String(text ?? '')
  if (event === 'onChangeText') {
    search.onChange?.(textInputChangeEvent(value))
    return
  }
  const handler = Object.entries(search).find(([name]) => name === event)?.[1]
  if (typeof handler === 'function')
    Reflect.apply(handler, undefined, [{ nativeEvent: { text: value } }])
}

// UIKit's blur styles (PeachBlurStyle in core-abi/ios/PeachContainer.h), and none
export type BlurEffect =
  | 'none'
  | 'extraLight'
  | 'light'
  | 'dark'
  | 'regular'
  | 'prominent'
  | 'systemUltraThinMaterial'
  | 'systemThinMaterial'
  | 'systemMaterial'
  | 'systemThickMaterial'
  | 'systemChromeMaterial'
  | 'systemUltraThinMaterialLight'
  | 'systemThinMaterialLight'
  | 'systemMaterialLight'
  | 'systemThickMaterialLight'
  | 'systemChromeMaterialLight'
  | 'systemUltraThinMaterialDark'
  | 'systemThinMaterialDark'
  | 'systemMaterialDark'
  | 'systemThickMaterialDark'
  | 'systemChromeMaterialDark'

// the transitions the iOS stack hosts; the slides name UIKit's own push
export const nativeStackAnimations = [
  'default',
  'none',
  'fade',
  'fade_from_bottom',
  'flip',
  'simple_push',
  'slide_from_bottom',
] as const
export const defaultStackAnimations = [
  'slide_from_right',
  'slide_from_left',
  'ios_from_right',
  'ios_from_left',
] as const
export type StackAnimation =
  | (typeof nativeStackAnimations)[number]
  | (typeof defaultStackAnimations)[number]

type HeaderTitleRenderer<Color> = {
  render(props: { children: string; tintColor?: Color }): ReactNode
}['render']

export interface UIKitStackOptions<
  Color = ColorValue,
  Text extends {
    fontFamily?: string | undefined
    fontSize?: number | undefined
    color?: Color | undefined
  } = TextStyle<Color>,
  View extends { backgroundColor?: Color | undefined } = ViewStyle<Color>,
> {
  title?: string
  headerTitle?: string | HeaderTitleRenderer<Color>
  headerSubtitle?: string
  headerBackground?: () => ReactNode
  headerTitleStyle?: StyleProp<Text>
  headerTitleAlign?: 'left' | 'center'
  headerLargeTitleEnabled?: boolean
  headerLargeTitleStyle?: StyleProp<
    Pick<Text, 'fontFamily' | 'fontSize' | 'color'> & { fontWeight?: string | number }
  >
  headerLargeStyle?: StyleProp<Pick<View, 'backgroundColor'>>
  headerLargeTitleShadowVisible?: boolean
  headerLeft?(props: HeaderContext<Color>): ReactNode
  headerRight?(props: HeaderContext<Color>): ReactNode
  headerShown?: boolean
  headerTintColor?: Color
  headerStyle?: StyleProp<View>
  contentStyle?: StyleProp<View>
  /** What the screen does while hidden: stays live, pauses, or unmounts. */
  inactive?: InactiveMode
  headerTransparent?: boolean
  headerBlurEffect?: BlurEffect
  headerShadowVisible?: boolean
  headerBackTitle?: string
  headerBackIcon?: HeaderIcon
  headerBackTitleStyle?: StyleProp<Pick<Text, 'fontFamily' | 'fontSize'>>
  headerBackVisible?: boolean
  headerBackButtonMenuEnabled?: boolean
  headerBackButtonDisplayMode?: 'default' | 'generic' | 'minimal'
  headerNavigationItemStyle?: 'navigator' | 'browser' | 'editor'
  headerMinimizationBehavior?: 'automatic' | 'never' | 'onScrollDown' | 'onScrollUp'
  headerRestorationBehavior?: 'automatic' | 'atScrollEdge'
  safeAreaAdjustment?: 'automatic' | 'enabled' | 'disabled'
  headerLeftBackgroundVisible?: boolean
  headerRightBackgroundVisible?: boolean
  unstable_headerInsets?: {
    top?: boolean
    left?: boolean
    bottom?: boolean
    right?: boolean
  }
  presentation?: string
  popover?: {
    preferredContentSize?: { width: number; height: number }
    permittedArrowDirections?: ('up' | 'down' | 'left' | 'right')[]
    passthroughViewIdentifiers?: string[]
  } & (
    | {
        sourceIdentifier: string
        sourceRect?: { x: number; y: number; width: number; height: number }
        sourceBarButtonItemIdentifier?: never
      }
    | {
        sourceBarButtonItemIdentifier: string
        sourceIdentifier?: never
        sourceRect?: never
      }
  )
  adaptivePresentation?: 'none' | 'formSheet' | 'fullScreenModal' | 'transparentModal'
  transitioningDelegate?: string
  preferredTransition?:
    | 'coverVertical'
    | 'flipHorizontal'
    | 'crossDissolve'
    | 'partialCurl'
    | ({ type: 'zoom' } & (
        | { sourceIdentifier: string; sourceBarButtonItemIdentifier?: never }
        | { sourceBarButtonItemIdentifier: string; sourceIdentifier?: never }
      ))
  animation?: StackAnimation
  animationDuration?: number
  animationTypeForReplace?: 'push' | 'pop'
  gestureEnabled?: boolean
  hidesBottomBarWhenPushed?: boolean
  keyboardHandlingEnabled?: boolean
  gestureDirection?: 'horizontal' | 'vertical'
  fullScreenGestureEnabled?: boolean
  fullScreenGestureShadowEnabled?: boolean
  animationMatchesGesture?: boolean
  gestureResponseDistance?: {
    start?: number
    end?: number
    top?: number
    bottom?: number
  }
  scrollEdgeEffects?: Partial<
    Record<'top' | 'bottom' | 'left' | 'right', 'automatic' | 'hard' | 'soft' | 'hidden'>
  >
  statusBarStyle?: 'auto' | 'inverted' | 'light' | 'dark'
  statusBarHidden?: boolean
  statusBarAnimation?: 'fade' | 'slide' | 'none'
  autoHideHomeIndicator?: boolean
  orientation?:
    | 'default'
    | 'all'
    | 'portrait'
    | 'portrait_up'
    | 'portrait_down'
    | 'landscape'
    | 'landscape_left'
    | 'landscape_right'
  sheetAllowedDetents?: number[] | 'fitToContents'
  sheetLargestUndimmedDetentIndex?: number | 'last' | 'none'
  sheetGrabberVisible?: boolean
  sheetCornerRadius?: number
  sheetExpandsWhenScrolledToEdge?: boolean
  sheetInitialDetentIndex?: number | 'last'
  sheetSelectedDetentIndex?: number | 'last'
  sheetPreferredContentSizeWidth?: number
  sheetWidthFollowsPreferredContentSizeWhenEdgeAttached?: boolean
  sheetPrefersPageSizing?: boolean
  sheetSourceIdentifier?: string
  sheetBackgroundEffect?: Partial<
    Record<
      number,
      | BlurEffect
      | {
          type: 'glass'
          style?: 'regular' | 'clear'
          tintColor?: Color
          isInteractive?: boolean
        }
    >
  >
  sheetPrefersEdgeAttachedInCompactHeight?: boolean
  sheetPlacement?: 'automatic' | 'leading' | 'center' | 'trailing'
  sheetShouldOverflowTopInset?: boolean
  sheetResizeAnimationEnabled?: boolean
  sheetElevation?: number
  unstable_sheetFooter?: () => ReactNode
  unstable_headerLeftItems?(props: HeaderContext<Color>): HeaderItem<Color, Text>[]
  unstable_headerRightItems?(props: HeaderContext<Color>): HeaderItem<Color, Text>[]
  headerSearchBarOptions?: HeaderSearchOptions<Color>
}
