import { type Ref } from 'react';
import type { ScrollProps } from "./scrollTypes.js";
export type { ScrollEvent, ScrollHandle, ScrollProps } from "./scrollTypes.js";
export declare function Scroll({ axis, children, contentInset, contentStyle, enabled, gesture, onContentLayout, onScroll, onViewportLayout, paging, ref, scrollOffset, showsHorizontalScrollIndicator, showsVerticalScrollIndicator, startsAtEnd, style, 'data-testid': testID, 'data-one-id': interactionId, 'data-one-ignore': interactionIgnore, viewportRef, }: ScrollProps & {
    viewportRef?: Ref<HTMLDivElement>;
}): import("react").JSX.Element;
