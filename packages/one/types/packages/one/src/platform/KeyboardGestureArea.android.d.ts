import { type ComponentPropsWithoutRef } from 'react';
type KeyboardGestureAreaProps = ComponentPropsWithoutRef<'div'> & {
    enableSwipeToDismiss?: boolean;
    showOnSwipeUp?: boolean;
    interpolator?: 'ios' | 'linear';
    offset?: number;
    pointerEvents?: 'box-none';
};
export declare function KeyboardGestureArea({ enableSwipeToDismiss, showOnSwipeUp, interpolator, offset, pointerEvents, ...props }: KeyboardGestureAreaProps): import("react").JSX.Element;
export {};
