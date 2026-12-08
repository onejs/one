import type { ViewProps } from "../../style/nativeStyleTypes.js";
import type { PropsWithChildren } from 'react';
export type KeyboardGestureAreaProps = {
    interpolator?: 'ios' | 'linear';
    showOnSwipeUp?: boolean;
    enableSwipeToDismiss?: boolean;
    offset?: number;
    textInputNativeID?: string;
} & ViewProps;
export type OverKeyboardViewProps = PropsWithChildren<{
    visible: boolean;
}>;
export type KeyboardBackgroundViewProps = PropsWithChildren<ViewProps>;
export type KeyboardExtenderProps = PropsWithChildren<{
    enabled?: boolean;
    transparent?: boolean;
}>;
export type KeyboardToolbarGroupViewProps = PropsWithChildren<ViewProps>;
export type ClippingScrollViewProps = PropsWithChildren<ViewProps & {
    contentInsetBottom?: number;
    contentInsetTop?: number;
    applyWorkaroundForContentInsetHitTestBug?: boolean;
}>;
