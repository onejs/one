import type { PopupSide } from "./popover.js";
export type Point = {
    x: number;
    y: number;
};
export declare function centerOf(element: Element): Point;
export declare function rectCenter(rect: Pick<DOMRectReadOnly, 'left' | 'top' | 'width' | 'height'>): Point;
export declare function laidOutRect(element: HTMLElement): {
    left: number;
    top: number;
    right: number;
    bottom: number;
    width: number;
    height: number;
};
export declare function untransformedRect(rect: DOMRectReadOnly, style: ReturnType<typeof getComputedStyle>, width: number, height: number): {
    left: number;
    top: number;
    right: number;
    bottom: number;
    width: number;
    height: number;
};
export declare function transformOrigin(element: HTMLElement, anchor: Element): void;
export declare function positionPopupArrow(popup: HTMLElement, trigger: Element, arrow: HTMLElement, side: PopupSide): void;
export type GlideFrom = Point & {
    width: string;
    height: string;
    offset?: Point;
};
export declare function glideFrom(element: HTMLElement, anchor?: Element | null): GlideFrom;
export declare function glide(element: HTMLElement, from: GlideFrom, anchor?: Element): Promise<boolean>;
