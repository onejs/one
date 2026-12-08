import type { UIScrollView } from "../../native/apple/sdk/ios-types/UIKit.js";
import type { GesturePlan } from "./gesturePlan.js";
import type { NativeHandleCallback } from "./nativeHandle.ios.js";
import type { OneInteractionTargetProps } from "./profiler/types.js";
import type { ScrollInsetOptions } from "./scrollInsetTypes.js";
import type { ScrollOffsetTarget } from "./scrollOffsetPlan.js";
import type { CSSProperties, ReactNode, Ref } from 'react';
type Size = {
    width: number;
    height: number;
};
type Point = {
    x: number;
    y: number;
};
export type ScrollEvent = {
    phase: 'scroll' | 'drag-start' | 'drag-end' | 'momentum-start' | 'momentum-end' | 'scroll-to-top';
    userInitiated: boolean;
    offset: Point;
    velocity: Point;
    viewport: Size;
    content: Size;
};
export type ScrollHandle = {
    scrollTo(options: Point & {
        animated?: boolean;
    }): void;
    scrollToEnd(options?: {
        animated?: boolean;
    }): void;
};
export type ScrollProps = ScrollInsetOptions & OneInteractionTargetProps & {
    contentInset?: Partial<{
        top: number;
        right: number;
        bottom: number;
        left: number;
    }>;
    refresh?: {
        refreshing: boolean;
        offset: number;
        onRefresh(): void;
    };
    children: ReactNode;
    ref?: Ref<ScrollHandle>;
    style?: CSSProperties;
    contentStyle?: CSSProperties;
    axis?: 'x' | 'y';
    enabled?: boolean;
    gesture?: GesturePlan;
    paging?: boolean;
    bounces?: boolean;
    directionalLockEnabled?: boolean;
    onNativeHandle?: NativeHandleCallback<UIScrollView>;
    snapOffsets?: number[];
    deceleration?: 'normal' | 'fast';
    'data-testid'?: string;
    scrollEventThrottle?: number;
    scrollOffset?: ScrollOffsetTarget;
    onScroll?(event: ScrollEvent): void;
    onViewportLayout?(size: Size): void;
    onContentLayout?(size: Size): void;
};
export {};
