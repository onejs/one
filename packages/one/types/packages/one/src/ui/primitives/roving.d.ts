import { type FocusEvent, type KeyboardEvent } from 'react';
export type Orientation = 'horizontal' | 'vertical';
export type RovingOrientation = Orientation | 'both';
export declare function moveRovingFocus(event: {
    key: string;
    preventDefault: () => void;
    defaultPrevented: boolean;
    metaKey: boolean;
    ctrlKey: boolean;
    altKey: boolean;
    shiftKey: boolean;
}, container: HTMLElement, current: HTMLElement, items: HTMLElement[], { orientation, loop }: {
    orientation: RovingOrientation;
    loop: boolean;
}): HTMLElement | undefined;
export type RovingItem = {
    focusable: boolean;
    preferred: boolean;
};
export type RovingGroup = {
    orientation: RovingOrientation;
    tabbable: HTMLElement | null;
    register: (element: HTMLElement, item: RovingItem) => () => void;
    focused: (element: HTMLElement) => void;
    onKeyDown: (event: KeyboardEvent<HTMLElement>) => HTMLElement | undefined;
    onBlur: (event: FocusEvent<HTMLElement>) => void;
};
export declare const RovingContext: import("react").Context<RovingGroup | null>;
export declare function documentOrder(a: HTMLElement, b: HTMLElement): -1 | 1;
export declare function useRovingGroup({ orientation, loop, remember, }: {
    orientation: RovingOrientation;
    loop: boolean;
    remember: boolean;
}): RovingGroup;
export declare function useRovingItem(group: RovingGroup | null, item: RovingItem): {
    ref: import("react").Dispatch<import("react").SetStateAction<HTMLElement | null>>;
    tabIndex?: undefined;
    onFocus?: undefined;
} | {
    ref: import("react").Dispatch<import("react").SetStateAction<HTMLElement | null>>;
    tabIndex: number;
    onFocus: () => void;
};
