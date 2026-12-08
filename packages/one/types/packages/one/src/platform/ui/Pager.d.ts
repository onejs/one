import { type PagerRef } from "./pagerTypes.js";
export declare const Pager: import("react").ForwardRefExoticComponent<Omit<import("../../style/nativeStyleTypes.js").ViewProps, "aria-busy" | "aria-checked" | "aria-description" | "aria-disabled" | "aria-expanded" | "aria-hidden" | "aria-label" | "aria-selected" | "aria-valuemax" | "aria-valuemin" | "aria-valuenow" | "aria-valuetext" | "data-testid" | "id" | "role" | ("accessibilityElementsHidden" | "accessibilityHint" | "accessibilityLabel" | "accessibilityRole" | "accessibilityState" | "accessibilityValue" | "accessible" | "importantForAccessibility" | "nativeID" | "pointerEvents" | "testID")> & Pick<import("react").AriaAttributes, "aria-busy" | "aria-checked" | "aria-description" | "aria-disabled" | "aria-expanded" | "aria-hidden" | "aria-label" | "aria-selected" | "aria-valuemax" | "aria-valuemin" | "aria-valuenow" | "aria-valuetext"> & {
    'data-testid'?: string;
    id?: string;
    role?: import("react").AriaRole;
} & {
    children?: import("react").ReactNode;
    initialPage?: number;
    scrollEnabled?: boolean;
    orientation?: 'horizontal' | 'vertical';
    layoutDirection?: 'ltr' | 'rtl';
    offscreenPageLimit?: number;
    pageMargin?: number;
    overdrag?: boolean;
    overScrollMode?: 'auto' | 'always' | 'never';
    keyboardDismissMode?: 'none' | 'on-drag';
    edgeSwipeWidth?: number;
    onPageScroll?: (event: import("./pagerTypes.js").PagerScrollEvent) => void;
    onPageSelected?: (event: import("./pagerTypes.js").PagerSelectedEvent) => void;
    onPageScrollStateChanged?: (event: import("./pagerTypes.js").PagerScrollStateEvent) => void;
} & import("react").RefAttributes<PagerRef>>;
export type { PagerProps, PagerRef, PagerScrollEvent, PagerSelectedEvent, PagerScrollStateEvent, } from "./pagerTypes.js";
