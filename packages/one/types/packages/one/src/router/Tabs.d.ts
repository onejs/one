import { type Location, type Navigation } from "./navigation.js";
import { Protected, Screen, type LayoutNavigatorProps, type ScreenEntry, type UseStackResult } from "./Stack.js";
import { type StackFrame } from "./stackState.js";
import type { UITabBarController } from "../../native/apple/sdk/ios-types/UIKit.js";
import type { NativeHandleCallback } from "../platform/nativeHandle.ios.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
export type UseTabsResult = UseStackResult;
export interface TabsHostProps extends UseStackResult {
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
}
interface TabsLayoutProps extends LayoutNavigatorProps {
    compactTabNames?: readonly string[];
    onNativeHandle?: NativeHandleCallback<UITabBarController>;
}
export declare const TabsContext: import("react").Context<UseStackResult | undefined>;
export { TabsHostContext } from "./tabsHostContext.js";
export declare function useTabs(): UseTabsResult;
export declare function useVisitedScreens(value: UseStackResult | undefined, web?: boolean): ScreenEntry[];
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
    custom: import("react").ReactNode[];
    navigation: Navigation;
    layout: RouteModule | undefined;
};
declare function LayoutTabs(props: TabsLayoutProps): import("react").JSX.Element | null;
export declare const Tabs: typeof LayoutTabs & {
    Screen: typeof Screen;
    Protected: typeof Protected;
};
export { Tabs as NativeTabs };
