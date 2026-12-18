import { type ComponentType, type ReactElement, type ReactNode } from 'react';
import { type NavigationView } from "./hooks.js";
import { type InactiveMode } from "./inactive.js";
import { type RouteViewProps } from "./routeContext.js";
import { type ScreenSet } from "./routeRenderContext.js";
import { StackSearchBar, type StackHeaderProps } from "./stackHeader.js";
import { type StackFrame } from "./stackState.js";
import { type StackToolbarProps } from "./stackToolbar.js";
import type { UINavigationController } from "../../native/apple/sdk/ios-types/UIKit.js";
import type { IOSScreenHandles, NativeHandleCallback } from "../platform/nativeHandle.ios.js";
import type { NavigationEvent, NavigationTarget } from "./navigation.js";
import type { Href } from "./routeTypes.js";
import type { TabsScreenOptions } from "./tabOptions.js";
import type { UIKitStackOptions } from "./uikitStackTypes.js";
import type { RouteModule } from "../../../one-route-manifest/src/manifest.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
export type ScreenHeader<Options> = (props: {
    back?: {
        title: string | undefined;
        href: string | undefined;
    };
    options: Options;
    route: Pick<ScreenEntry, 'key' | 'name' | 'params'>;
    navigation: NavigationView;
}) => ReactNode;
export interface StackScreenOptions extends UIKitStackOptions {
    header?: ScreenHeader<StackScreenOptions>;
}
export interface CustomScreenOptions {
}
export interface ScreenOptions extends Omit<StackScreenOptions, 'header'>, Omit<TabsScreenOptions, 'header'>, CustomScreenOptions {
    header?: ScreenHeader<ScreenOptions>;
}
type ScreenListeners = {
    [Type in NavigationEvent['type']]?: (event: Extract<NavigationEvent, {
        type: Type;
    }>) => void;
};
export type ScreenOptionsInput<Options> = Options | ((props: {
    route: {
        name: string;
        params: RouteParams;
    };
}) => Options);
export interface ScreenProps<Options = ScreenOptions> {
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
    options?: ScreenOptionsInput<Options>;
}
export type NavigatorScreen<Options> = (props: ScreenProps<Options>) => null;
export interface ProtectedProps {
    guard: boolean;
    redirectTo?: NavigationTarget;
    children?: ReactNode;
}
export declare function Screen({ options, children }: ScreenProps): null;
export declare const StackScreen: NavigatorScreen<StackScreenOptions>;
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
    screens: Map<string, Pick<ScreenProps<ScreenOptions>, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
    denied: Map<string, NavigationTarget | undefined>;
    custom: ReactNode[];
    controls: ReactNode[];
};
export interface LayoutNavigatorProps<Options = ScreenOptions> {
    children?: ReactNode;
    initialRouteName?: string;
    screenOptions?: ScreenOptionsInput<Options>;
}
export declare function resolveScreenOptions(defaults: ScreenProps['options'], screen: ScreenProps['options'], name: string, params: RouteParams): ScreenOptions;
export declare function NavigatorScreens({ screens, focused, inactive, }: ScreenSet & {
    inactive: InactiveMode;
}): import("react").JSX.Element[];
export declare function useLayoutNavigator({ children, initialRouteName }: LayoutNavigatorProps): {
    config: {
        screens: Map<string, Pick<ScreenProps<ScreenOptions>, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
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
        screens: Map<string, Pick<ScreenProps<ScreenOptions>, "getId" | "initialParams" | "listeners" | "onNativeHandle" | "options">>;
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
interface StackLayoutProps extends LayoutNavigatorProps<StackScreenOptions> {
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
    Screen: NavigatorScreen<StackScreenOptions>;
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
export type StackScreenProps = ScreenProps<StackScreenOptions>;
export {};
