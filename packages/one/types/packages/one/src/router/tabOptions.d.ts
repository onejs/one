import { type ComponentType, type ReactNode } from 'react';
import type { ColorValue, StyleProp, TextStyle, ViewStyle } from "../style/nativeStyleTypes.js";
import type { NativeTabGroupOptions, NativeTabPlacement, TabBarBlurEffect, TabBarSystemItem } from "./nativeTabTypes.js";
import type { Href } from "./routeTypes.js";
import type { ScreenHeader } from "./Stack.js";
import type { BarImageSource, UIKitStackOptions } from "./uikitStackTypes.js";
export declare const tabHeaderOptionKeys: readonly ["title", "header", "headerTitle", "headerSubtitle", "headerBackground", "headerTitleStyle", "headerTitleAlign", "headerLargeTitleEnabled", "headerLargeTitleStyle", "headerLargeStyle", "headerLargeTitleShadowVisible", "headerLeft", "headerRight", "headerShown", "headerTintColor", "headerStyle", "headerTransparent", "headerBlurEffect", "headerShadowVisible", "headerBackTitle", "headerBackIcon", "headerBackTitleStyle", "headerBackVisible", "headerBackButtonMenuEnabled", "headerBackButtonDisplayMode", "headerNavigationItemStyle", "headerMinimizationBehavior", "headerRestorationBehavior", "safeAreaAdjustment", "headerLeftBackgroundVisible", "headerRightBackgroundVisible", "unstable_headerInsets", "scrollEdgeEffects", "unstable_headerLeftItems", "unstable_headerRightItems", "headerSearchBarOptions"];
export declare const autoTabStackOptionKeys: readonly ["title", "header", "headerTitle", "headerSubtitle", "headerBackground", "headerTitleStyle", "headerTitleAlign", "headerLargeTitleEnabled", "headerLargeTitleStyle", "headerLargeStyle", "headerLargeTitleShadowVisible", "headerLeft", "headerRight", "headerShown", "headerTintColor", "headerStyle", "headerTransparent", "headerBlurEffect", "headerShadowVisible", "headerBackTitle", "headerBackIcon", "headerBackTitleStyle", "headerBackVisible", "headerBackButtonMenuEnabled", "headerBackButtonDisplayMode", "headerNavigationItemStyle", "headerMinimizationBehavior", "headerRestorationBehavior", "safeAreaAdjustment", "headerLeftBackgroundVisible", "headerRightBackgroundVisible", "unstable_headerInsets", "scrollEdgeEffects", "unstable_headerLeftItems", "unstable_headerRightItems", "headerSearchBarOptions", "contentStyle", "inactive", "statusBarStyle", "statusBarHidden", "statusBarAnimation", "autoHideHomeIndicator", "orientation", "keyboardHandlingEnabled"];
type TabStackOptionKey = Exclude<(typeof autoTabStackOptionKeys)[number], 'header'>;
export interface TabsScreenOptions extends Pick<UIKitStackOptions, TabStackOptionKey> {
    header?: ScreenHeader<TabsScreenOptions>;
    tabBarActiveTintColor?: ColorValue;
    tabBarInactiveTintColor?: ColorValue;
    tabBarActiveIndicatorColor?: ColorValue;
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
    href?: Extract<Href, string> | null;
    tabBarSystemItem?: TabBarSystemItem;
    tabBarVisibilityAnimationEnabled?: boolean;
    sceneStyle?: StyleProp<ViewStyle>;
    tabBarIcon?: TabBarIcon;
    tabBarLabel?: string;
    tabBarBadge?: string | number;
    tabBarAccessibilityLabel?: string;
    tabBarButtonTestID?: string;
}
type ResolvedTabIcon = {
    type: 'image';
    source: BarImageSource;
    imageMode: 'original' | 'template';
    name?: never;
    mode?: never;
} | {
    type: 'sfSymbol' | 'xcasset';
    name: string;
    mode: 'default' | 'monochrome' | 'original';
    source?: never;
    imageMode?: never;
};
export type TabIconProps = {
    color: ColorValue;
    size: number;
    focused: boolean;
};
export type TabIconDescriptor = {
    type: 'image';
    source: BarImageSource | BarImageSource[];
    tinted?: boolean;
} | {
    type: 'sfSymbol' | 'xcasset';
    name: string;
    renderingMode?: 'monochrome' | 'multicolor' | 'hierarchical' | 'palette';
};
export type TabBarIcon = TabIconDescriptor | ComponentType<TabIconProps> | ((props: TabIconProps) => ReactNode | TabIconDescriptor);
export declare function tabIconValue(value: unknown, props: TabIconProps): unknown;
export declare function resolveTabIcon(icon: unknown): ResolvedTabIcon | undefined;
export {};
