export type { SFSymbolName } from './generated/sfSymbolNames'
export type * from './generated/types'
export type * from './generated/controlTypes'
export type * from './generated/sheetTypes'
export type * from './generated/popoverTypes'
export type * from './generated/containerTypes'
export type * from './listTypes'
export type {
  CanvasColorMode,
  CanvasPoint,
  CanvasProps,
  CanvasRect,
  CanvasSize,
  CanvasSymbol,
  CanvasText,
  FillStyle,
  GraphicsContext,
  RoundedCornerStyle,
  StrokeStyle,
} from './canvas'
export type * from './gridTypes'
export type * from './groupTypes'
export type { MapControlsSlot, MapWithControlsProps } from './mapControls'
import type { ViewProps } from '../style/nativeStyleTypes'
import type { OneNativeStyle, SDKLabelStyle } from './generated/controlTypes'
import type { SFSymbolName } from './generated/sfSymbolNames'
import type {
  AdaptableTabBarPlacement,
  SpringLoadingBehavior,
  TabCustomizationBehavior,
  TabPlacement,
  TabRole,
  TabSectionExpansion,
  TabViewStyle,
  Visibility,
} from './generated/swiftui'
import type { TabViewSlotName } from './generated/viewSlots'
import type { ReactNode } from 'react'

// the TabContent modifiers a Tab and a TabSection share, named and shaped as SwiftUI
// declares them. `for` lists the placements a variadic `for placements:` receives.
export interface TabContentProps {
  disabled?: boolean
  hidden?: boolean
  customizationID?: string
  customizationBehavior?: {
    behavior: TabCustomizationBehavior
    for?: readonly AdaptableTabBarPlacement[]
  }
  defaultVisibility?: {
    visibility: Visibility
    for?: readonly AdaptableTabBarPlacement[]
  }
  springLoadingBehavior?: SpringLoadingBehavior
  accessibilityLabel?: string
  accessibilityHint?: string
  accessibilityValue?: string
  accessibilityIdentifier?: string
  help?: string
}
export interface TabProps extends TabContentProps {
  value: string
  titleKey: string
  // a tab label shows an SF Symbol or an asset catalog image, never both.
  systemImage?: SFSymbolName | ''
  image?: string
  // the tab item's label style, as .labelStyle on its Label: 'iconOnly' drops the title
  // from the bar and keeps it for accessibility.
  labelStyle?: SDKLabelStyle
  badge?: string | number
  role?: TabRole
  tabPlacement?: TabPlacement
  testID?: string
  // each page sits in a NavigationStack, which gives it a title and toolbar. pass false for a
  // page that is its own navigation container, such as Swift.NavigationSplitView: SwiftUI
  // renders no columns for a split view nested in a stack.
  navigationStack?: boolean
  // an action tab carries onPress instead of a page. Swift.TabView requires exactly one of them.
  onPress?: () => void
  // View modifiers on the page's content, as SwiftUI applies them inside a Tab.
  swiftStyle?: OneNativeStyle
  children?: ReactNode
}
export interface TabSectionProps extends TabContentProps {
  id: string
  title: string
  defaultSectionExpansion?: TabSectionExpansion
  // sectionActions renders SwiftUI Buttons in the sidebar section header.
  sectionActions?: readonly {
    id: string
    title: string
    systemImage?: SFSymbolName | ''
    onPress: () => void
  }[]
  children: ReactNode
}
export interface TabViewProps extends ViewProps {
  selection: string
  onSelectionChange: (value: string) => void
  // a tap on the selected tab, which changes no selection. UIKit asks the tab bar
  // controller's delegate before every selection, the selected tab included; tabs inside a
  // TabSection do not report it.
  onReselect?: (value: string) => void
  revision?: number
  tabViewStyle?: TabViewStyle
  // toolbarVisibility(_:for: .tabBar) on every page.
  tabBarVisibility?: Visibility
  // TabViewCustomization's Codable JSON. passing onCustomizationChange binds
  // tabViewCustomization; the JSON it reports is what to persist and pass back.
  customization?: string
  onCustomizationChange?: (customization: string) => void
  swiftStyle?: OneNativeStyle
  children: ReactNode
}

export interface TabViewSlotProps {
  name: TabViewSlotName
  height: number
  children: ReactNode
}

export interface TabViewBottomAccessoryProps {
  // tabViewBottomAccessory(isEnabled:), iOS 26.1: hides the accessory without remounting it.
  isEnabled?: boolean
  children?: ReactNode
  inline?: ReactNode
  expanded?: ReactNode
}

// when Swift.withAnimation's completion fires, as in SwiftUI's AnimationCompletionCriteria.
export type WithAnimationCompletionCriteria = 'logicallyComplete' | 'removed'
