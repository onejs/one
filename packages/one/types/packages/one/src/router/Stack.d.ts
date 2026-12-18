import { type ComponentType, type ReactElement, type ReactNode } from 'react';
import { type NavigationView } from "./hooks.js";
import { type InactiveMode } from "./inactive.js";
import { type SheetPresentationOptions } from "./Presentations.js";
import { type RouteViewProps } from "./routeContext.js";
import { type ScreenSet } from "./routeRenderContext.js";
import { StackSearchBar, type StackHeaderProps } from "./stackHeader.js";
import { type StackFrame } from "./stackState.js";
import { type StackToolbarProps } from "./stackToolbar.js";
import type { UINavigationController } from "../../native/apple/sdk/ios-types/UIKit.js";
import type { IOSScreenHandles, NativeHandleCallback } from "../platform/nativeHandle.ios.js";
import type { ColorValue, StyleProp, TextStyle, ViewStyle } from "../style/nativeStyleTypes.js";
import type { NativeTabGroupOptions, NativeTabPlacement, TabBarBlurEffect, TabBarSystemItem } from "./nativeTabTypes.js";
import type { NavigationEvent, NavigationTarget } from "./navigation.js";
import type { Href } from "./routeTypes.js";
import type { TabBarIcon } from "./tabOptions.js";
import type { HeaderSearchOptions, UIKitStackOptions } from "./uikitStackTypes.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export type ScreenOptions = SheetPresentationOptions & {
    header?: (props: {
        back?: {
            title: string | undefined;
            href: string | undefined;
        };
        options: ScreenOptions;
        route: Pick<ScreenEntry, 'key' | 'name' | 'params'>;
        navigation: NavigationView;
    }) => ReactNode;
    headerTitle?: UIKitStackOptions['headerTitle'];
    headerSubtitle?: UIKitStackOptions['headerSubtitle'];
    headerTintColor?: UIKitStackOptions['headerTintColor'];
    headerBackVisible?: UIKitStackOptions['headerBackVisible'];
    unstable_headerLeftItems?: UIKitStackOptions['unstable_headerLeftItems'];
    unstable_headerRightItems?: UIKitStackOptions['unstable_headerRightItems'];
    headerBackground?: UIKitStackOptions['headerBackground'];
    headerBackIcon?: UIKitStackOptions['headerBackIcon'];
    headerBackButtonDisplayMode?: UIKitStackOptions['headerBackButtonDisplayMode'];
    hidesBottomBarWhenPushed?: UIKitStackOptions['hidesBottomBarWhenPushed'];
    headerMinimizationBehavior?: UIKitStackOptions['headerMinimizationBehavior'];
    headerRestorationBehavior?: UIKitStackOptions['headerRestorationBehavior'];
    safeAreaAdjustment?: UIKitStackOptions['safeAreaAdjustment'];
    keyboardHandlingEnabled?: boolean;
    inactive?: InactiveMode;
    presentation?: string;
    popover?: UIKitStackOptions['popover'];
    adaptivePresentation?: UIKitStackOptions['adaptivePresentation'];
    transitioningDelegate?: UIKitStackOptions['transitioningDelegate'];
    preferredTransition?: UIKitStackOptions['preferredTransition'];
    sheetSelectedDetentIndex?: UIKitStackOptions['sheetSelectedDetentIndex'];
    sheetPrefersPageSizing?: UIKitStackOptions['sheetPrefersPageSizing'];
    sheetSourceIdentifier?: UIKitStackOptions['sheetSourceIdentifier'];
    sheetBackgroundEffect?: UIKitStackOptions['sheetBackgroundEffect'];
    sheetWidthFollowsPreferredContentSizeWhenEdgeAttached?: UIKitStackOptions['sheetWidthFollowsPreferredContentSizeWhenEdgeAttached'];
    headerSearchBarOptions?: HeaderSearchOptions;
    tabBarActiveTintColor?: ColorValue;
    tabBarInactiveTintColor?: ColorValue;
    tabBarItemLabelVisibilityMode?: 'auto' | 'selected' | 'labeled' | 'unlabeled';
    tabBarLabelStyle?: Pick<TextStyle, 'color' | 'fontFamily' | 'fontSize' | 'fontStyle' | 'fontWeight'>;
    tabBarLabelPositionAdjustment?: Partial<Record<'stacked' | 'inline' | 'compactInline', {
        horizontal?: number;
        vertical?: number;
    }>>;
    tabBarBadgeStyle?: {
        backgroundColor?: ColorValue;
        color?: ColorValue;
    };
    tabBarStyle?: {
        backgroundColor?: ColorValue;
        shadowColor?: ColorValue;
        display?: 'flex' | 'none';
    };
    tabBarHidden?: boolean;
    tabBarHiddenAnimationEnabled?: boolean;
    tabBarHiddenTransition?: 'system' | 'attached';
    tabBarScrollEdgeAppearance?: {
        backgroundColor?: ColorValue;
        shadowColor?: ColorValue;
        blurEffect?: TabBarBlurEffect;
    } | null;
    tabBarBlurEffect?: TabBarBlurEffect;
    tabBarMinimizeBehavior?: 'automatic' | 'none' | 'onScrollDown' | 'onScrollUp';
    tabBarRepeatedPressBehavior?: {
        popToTop?: boolean;
        scrollToTop?: boolean;
    };
    tabBarControllerMode?: 'auto' | 'tabBar' | 'tabSidebar';
    tabBarSidebarPreferredPlacement?: 'auto' | 'sidebar' | 'tabBar';
    tabBarBottomAccessory?: (environment: 'regular' | 'inline') => ReactNode;
    lazy?: boolean;
    popToTopOnBlur?: boolean;
    tabBarRole?: 'prominent' | 'search';
    tabBarSearchAutoFocus?: boolean;
    tabGroup?: NativeTabGroupOptions;
    tabCustomizationIdentifier?: string;
    tabBarItemPlacement?: NativeTabPlacement;
    tabBarItemAllowsHiding?: boolean;
    tabBarSelectionEnabled?: boolean;
    action?: Href;
    tabBarSystemItem?: TabBarSystemItem;
    tabBarVisibilityAnimationEnabled?: boolean;
    sceneStyle?: StyleProp<ViewStyle>;
    title?: string;
    headerShown?: boolean;
    headerTransparent?: boolean;
    gestureEnabled?: boolean;
    tabBarIcon?: TabBarIcon;
    tabBarLabel?: string;
    tabBarBadge?: string | number;
    tabBarAccessibilityLabel?: string;
    tabBarButtonTestID?: string;
    [key: string]: unknown;
};
type ScreenListeners = {
    [Type in NavigationEvent['type']]?: (event: Extract<NavigationEvent, {
        type: Type;
    }>) => void;
};
interface ScreenProps {
    name?: string;
    children?: ReactNode;
    initialParams?: RouteParams;
    onNativeHandle?: NativeHandleCallback<IOSScreenHandles>;
    getId?: (props: {
        params?: RouteParams;
    }) => string | undefined;
    redirect?: boolean;
    listeners?: ScreenListeners | ((props: {
        route: Pick<ScreenEntry, 'key' | 'name' | 'params'>;
        navigation: NavigationView;
    }) => ScreenListeners);
    options?: ScreenOptions | ((props: {
        route: {
            name: string;
            params: RouteParams;
        };
    }) => ScreenOptions);
}
export interface ProtectedProps {
    guard: boolean;
    redirectTo?: NavigationTarget;
    children?: ReactNode;
}
export declare function Screen({ options, children }: ScreenProps): null;
export declare function Protected({ guard, children }: ProtectedProps): ReactNode;
export interface ScreenEntry {
    key: string;
    name: string;
    params: RouteParams;
    href: Extract<Href, string>;
    isFocused: boolean;
    element: ReactElement<RouteViewProps>;
    options: ScreenOptions;
    listeners?: ScreenProps['listeners'];
    onNativeHandle?: ScreenProps['onNativeHandle'];
    zoom?: string;
}
export declare function NavigatorScreenListeners({ screens }: {
    screens: ScreenEntry[];
}): (import("react").JSX.Element | null)[];
export declare const StackHostContext: import("react").Context<ComponentType<ScreenSet & {
    dismissTo(key: string, completedNatively: boolean): void;
    stagedCard?: {
        screen: ScreenEntry;
        active: boolean;
    };
    onNativeHandle?: NativeHandleCallback<UINavigationController>;
}> | undefined>;
export declare function layoutChildren(children: ReactNode, aliases?: ReadonlyMap<string, string>): {
    screens: Map<string, Pick<ScreenProps, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
    denied: Map<string, NavigationTarget | undefined>;
    custom: ReactNode[];
    controls: ReactNode[];
};
export interface LayoutNavigatorProps {
    children?: ReactNode;
    initialRouteName?: string;
    screenOptions?: ScreenProps['options'];
}
export declare function resolveScreenOptions(defaults: ScreenProps['options'], screen: ScreenProps['options'], name: string, params: RouteParams): ScreenOptions;
export declare function NavigatorScreens({ screens, focused, inactive, }: ScreenSet & {
    inactive: InactiveMode;
}): import("react").JSX.Element[];
export declare function useLayoutNavigator({ children, initialRouteName }: LayoutNavigatorProps): {
    config: {
        screens: Map<string, Pick<ScreenProps, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
        denied: Map<string, NavigationTarget | undefined>;
        custom: ReactNode[];
        controls: ReactNode[];
    };
    frames: StackFrame[];
    current: StackFrame | undefined;
    denied: boolean | undefined;
    parentFocused: boolean;
    layout: RouteModule | undefined;
    paramDefaults: RouteParams | undefined;
    state: import("./navigation.js").NavigationState;
    entry: import("./navigation.js").Entry | undefined;
    screenKey: number | undefined;
    scope: import("./routeRenderContext.js").RouteScope | null;
};
export declare function useStackLayout(props: LayoutNavigatorProps): {
    value: {
        screens: ScreenEntry[];
        focused: ScreenEntry;
    } | undefined;
    config: {
        screens: Map<string, Pick<ScreenProps, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
        denied: Map<string, NavigationTarget | undefined>;
        custom: ReactNode[];
        controls: ReactNode[];
    };
    frames: StackFrame[];
    layout: RouteModule | undefined;
    navigation: import("./navigation.js").Navigation;
    state: import("./navigation.js").NavigationState;
    entry: import("./navigation.js").Entry | undefined;
    screenKey: number | undefined;
    scope: import("./routeRenderContext.js").RouteScope | null;
    parentFocused: boolean;
    buildScreen: (frame: StackFrame, isFocused: boolean) => ScreenEntry | undefined;
};
interface StackLayoutProps extends LayoutNavigatorProps {
    onNativeHandle?: NativeHandleCallback<UINavigationController>;
}
declare function LayoutStack(props: StackLayoutProps): import("react").JSX.Element | null;
export declare function WebToolbarItems({ screen, canGoBack, }: {
    screen: ScreenEntry;
    canGoBack?: boolean;
}): import("react").JSX.Element | null;
export declare function WebStackScreens({ screens, dismissTo, }: {
    screens: ScreenEntry[];
    dismissTo(key: string): void;
}): import("react").JSX.Element;
export declare const Stack: typeof LayoutStack & {
    Screen: typeof Screen;
    Protected: typeof Protected;
    Header: ((_props: StackHeaderProps) => null) & {
        Title: (_props: import("./stackHeader.js").StackHeaderTitleProps) => null;
        Left: (_props: import("./stackHeader.js").StackHeaderLeftProps) => null;
        Right: (_props: import("./stackHeader.js").StackHeaderLeftProps) => null;
        BackButton: (_props: import("./stackHeader.js").StackHeaderBackButtonProps) => null;
        SearchBar: typeof StackSearchBar;
    };
    SearchBar: typeof StackSearchBar;
    Toolbar: ((props: StackToolbarProps) => import("react").JSX.Element | null) & {
        Picker: <Value extends string | number>(_props: {
            value: Value;
            onValueChange(value: Value): void;
            children?: ReactNode;
        }) => null;
        Button: (_props: import("./stackToolbar.js").StackToolbarButtonProps) => null;
        Menu: (_props: import("./stackToolbar.js").StackToolbarMenuProps) => null;
        MenuAction: (_props: import("./stackToolbar.js").StackToolbarMenuActionProps) => null;
        Label: (_props: import("./stackToolbar.js").StackToolbarLabelProps) => null;
        Icon: (_props: import("./stackToolbar.js").StackToolbarIconProps) => null;
        Badge: (_props: import("./stackToolbar.js").StackToolbarBadgeProps) => null;
        Spacer: (_props: import("./stackToolbar.js").StackToolbarSpacerProps) => null;
        SearchBarSlot: (_props: import("./stackToolbar.js").StackToolbarSearchBarSlotProps) => null;
    };
};
export type StackScreenOptions = UIKitStackOptions & ScreenOptions;
export type { ScreenProps as StackScreenProps };
