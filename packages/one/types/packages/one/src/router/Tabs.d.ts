import { type ReactNode } from 'react';
import { type Location, type Navigation } from "./navigation.js";
import { type ScreenSet } from "./routeRenderContext.js";
import { Protected, type LayoutNavigatorProps, type ScreenEntry, type NavigatorScreen, type ScreenProps } from "./Stack.js";
import { type StackFrame } from "./stackState.js";
import type { UITabBarController } from "../../native/apple/sdk/ios-types/UIKit.js";
import type { NativeHandleCallback } from "../platform/nativeHandle.ios.js";
import type { TabsScreenOptions } from "./tabOptions.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
export interface TabsHostProps extends ScreenSet {
    visited: ScreenEntry[];
    select(name: string, immediate?: boolean): void;
    targets: ReadonlyMap<string, string>;
    tabForLocation(location: Location): string | undefined;
    onNativeHandle?: NativeHandleCallback<UITabBarController>;
    compactTabNames?: readonly string[];
    adoptedScreensByTab?: ReadonlyMap<string, readonly ScreenEntry[]>;
    dismissAdopted?(tabName: string, targetScreenKey: string, completedNatively: boolean): void;
    tabsLayoutFile?: string;
    onTabPress?(name: string): boolean;
    tabBar?: ReactNode;
}
export interface TabBarRenderProps {
    selectedTab: string;
    selectTab(name: string): void;
}
interface TabsLayoutProps extends LayoutNavigatorProps<TabsScreenOptions> {
    compactTabNames?: readonly string[];
    onNativeHandle?: NativeHandleCallback<UITabBarController>;
    tabBar?(props: TabBarRenderProps): ReactNode;
}
export { TabsHostContext } from "./tabsHostContext.js";
export declare function useVisitedScreens(value: ScreenSet | undefined, web?: boolean): ScreenEntry[];
export declare function useTabLayout(props: LayoutNavigatorProps, native?: boolean): {
    tabs: {
        value: {
            screens: ScreenEntry[];
            focused: ScreenEntry;
        };
        targets: Map<string, string>;
        latest: Map<string, StackFrame>;
        tabForLocation: (location: Location) => string | undefined;
    } | null;
    custom: ReactNode[];
    navigation: Navigation;
    layout: RouteModule | undefined;
};
declare function LayoutTabs(props: TabsLayoutProps): import("react").JSX.Element | null;
export declare const Tabs: typeof LayoutTabs & {
    Screen: NavigatorScreen<TabsScreenOptions>;
    Protected: typeof Protected;
};
export { Tabs as NativeTabs };
export type TabsScreenProps = ScreenProps<TabsScreenOptions>;
