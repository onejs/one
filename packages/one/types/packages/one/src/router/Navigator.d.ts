import { useLayoutNavigation } from "./hooks.js";
import { Screen, type LayoutNavigatorProps, type ScreenEntry } from "./Stack.js";
import type { NavigatorState, NavigationRoute } from "./navigationState.js";
type Navigation = ReturnType<typeof useLayoutNavigation>;
type Descriptor = {
    route: NavigationRoute;
    options: ScreenEntry['options'];
    navigation: Navigation;
    render(): ScreenEntry['element'];
};
type NavigatorValue = {
    contextKey: string;
    state: NavigatorState;
    navigation: Navigation;
    descriptorsRef: {
        current: Record<string, Descriptor>;
    };
};
export declare function useNavigatorContext(): NavigatorValue;
declare function NavigatorSlot(): import("react").JSX.Element | null;
declare function NavigatorLayout(props: LayoutNavigatorProps): import("react").JSX.Element | null;
export declare const Navigator: typeof NavigatorLayout & {
    Slot: typeof NavigatorSlot;
    Screen: typeof Screen;
};
export {};
