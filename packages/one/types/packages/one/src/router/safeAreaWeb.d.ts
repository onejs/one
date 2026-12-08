import { type ComponentPropsWithRef, type CSSProperties, type ReactNode } from 'react';
import { type Metrics, type SafeAreaInitialProps, type SafeAreaMetrics, type SafeAreaViewOptions } from "./safeArea.js";
import type { StyleProp, ViewStyle } from "../style/nativeStyleTypes.js";
type WebStyle = CSSProperties | StyleProp<ViewStyle>;
type SafeAreaProviderProps = SafeAreaInitialProps & {
    children?: ReactNode;
    style?: WebStyle;
};
export declare const initialWindowMetrics: null;
export declare const initialWindowSafeAreaInsets: null;
export declare function initialSPAViewportMetrics(): Metrics;
export declare function SafeAreaProvider({ children, style, ...initial }: SafeAreaProviderProps): import("react").JSX.Element;
export declare function SafeAreaView({ edges, mode, style, ...props }: Omit<ComponentPropsWithRef<'div'>, 'style'> & SafeAreaViewOptions & {
    style?: WebStyle;
}): import("react").JSX.Element;
export * from "./safeArea.js";
export declare const SafeArea: Readonly<{
    Provider: typeof SafeAreaProvider;
    View: typeof SafeAreaView;
    initialMetrics: SafeAreaMetrics | null;
}>;
