export type Insets = {
    top: number;
    left: number;
    bottom: number;
    right: number;
};
type EdgeEffect = 'automatic' | 'hard' | 'soft' | 'hidden';
export type ScrollInsetOptions = {
    contentInsetAdjustmentBehavior?: 'automatic' | 'scrollableAxes' | 'never' | 'always';
    automaticallyAdjustKeyboardInsets?: boolean;
    alwaysBounceVertical?: boolean;
    keyboardDismissMode?: 'none' | 'on-drag' | 'interactive';
    scrollsToTop?: boolean;
    showsHorizontalScrollIndicator?: boolean;
    showsVerticalScrollIndicator?: boolean;
    automaticallyAdjustsScrollIndicatorInsets?: boolean;
    indicatorStyle?: 'default' | 'black' | 'white';
    scrollIndicatorInsets?: Partial<Insets>;
    maintainVisibleContentPosition?: {
        minIndexForVisible: number;
        autoscrollToTopThreshold?: number | null;
    } | null;
    contentInset?: Partial<Insets>;
    edgeEffects?: Partial<Record<keyof Insets, EdgeEffect>>;
    startsAtEnd?: boolean;
};
export {};
