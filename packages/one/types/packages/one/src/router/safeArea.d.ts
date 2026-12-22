import { type ComponentType, type ReactNode } from 'react';
export interface SafeAreaMetrics {
    cornerRadius?: number;
    insets: {
        top: number;
        right: number;
        bottom: number;
        left: number;
    };
    frame: {
        x: number;
        y: number;
        width: number;
        height: number;
    };
}
export type EdgeInsets = SafeAreaMetrics['insets'];
export type Rect = SafeAreaMetrics['frame'];
export type Metrics = SafeAreaMetrics;
export type Edge = keyof EdgeInsets;
export type EdgeMode = 'additive' | 'maximum' | 'off';
type EdgeRecord = Partial<Record<Edge, EdgeMode>>;
export type Edges = readonly Edge[] | Readonly<EdgeRecord>;
export type SafeAreaViewOptions = {
    mode?: 'padding' | 'margin';
    edges?: Edges;
};
export declare const safeAreaEdges: readonly Edge[];
export declare const safeAreaSides: {
    readonly padding: {
        readonly top: 'paddingTop';
        readonly right: 'paddingRight';
        readonly bottom: 'paddingBottom';
        readonly left: 'paddingLeft';
    };
    readonly margin: {
        readonly top: 'marginTop';
        readonly right: 'marginRight';
        readonly bottom: 'marginBottom';
        readonly left: 'marginLeft';
    };
};
export declare function safeAreaEdgeMode(edges: SafeAreaViewOptions['edges'], edge: Edge): EdgeMode;
export declare const emptyMetrics: SafeAreaMetrics;
export interface SafeAreaFrameStore {
    get: () => Rect;
    subscribe: (listener: () => void) => () => void;
    set: (next: Rect) => void;
}
export declare const SafeAreaInsetsContext: import("react").Context<{
    top: number;
    right: number;
    bottom: number;
    left: number;
} | null>;
export declare const SafeAreaFrameContext: import("react").Context<{
    x: number;
    y: number;
    width: number;
    height: number;
} | null>;
export declare const SafeAreaContext: import("react").Context<{
    top: number;
    right: number;
    bottom: number;
    left: number;
} | null>;
export declare const SafeAreaConsumer: import("react").Consumer<{
    top: number;
    right: number;
    bottom: number;
    left: number;
} | null>;
export type SafeAreaInitialProps = {
    initialMetrics?: Metrics | null;
    initialSafeAreaInsets?: EdgeInsets | null;
};
export declare function SafeAreaMetricsProvider({ metrics, frameStore, children, }: {
    metrics: Metrics;
    frameStore?: SafeAreaFrameStore;
    children: ReactNode;
}): import("react").FunctionComponentElement<import("react").ProviderProps<SafeAreaFrameStore | null>> | import("react").FunctionComponentElement<import("react").ProviderProps<{
    x: number;
    y: number;
    width: number;
    height: number;
} | null>>;
export declare function useSafeAreaMetrics({ initialMetrics, initialSafeAreaInsets }: SafeAreaInitialProps, defaults?: SafeAreaMetrics): {
    metrics: {
        cornerRadius: number;
        insets: {
            top: number;
            right: number;
            bottom: number;
            left: number;
        };
        frame: {
            x: number;
            y: number;
            width: number;
            height: number;
        };
    };
    frameStore: SafeAreaFrameStore;
    update: (next: Metrics) => void;
};
export declare function useSafeAreaInsets(): {
    top: number;
    right: number;
    bottom: number;
    left: number;
};
export declare function useOptionalSafeAreaFrame(enabled: boolean): Rect;
export declare function useSafeAreaFrame(): Rect;
export declare function useSafeAreaCornerRadius(): number;
export declare const useSafeArea: typeof useSafeAreaInsets;
export type WithSafeAreaInsetsProps = {
    insets: EdgeInsets;
};
export declare function withSafeAreaInsets<Props extends object>(Component: ComponentType<Props & WithSafeAreaInsetsProps>): (props: Props) => import("react").ReactElement<Props & WithSafeAreaInsetsProps, string | import("react").JSXElementConstructor<any>>;
export {};
