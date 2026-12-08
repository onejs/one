import { ItemTransition } from "./ItemTransition.js";
import type { VirtualListProps } from "./virtualListTypes.js";
export type { VirtualListHandle, VirtualListMotion, VirtualListProps, } from "./virtualListTypes.js";
declare function WebVirtualList<T>(props: VirtualListProps<T>): import("react").JSX.Element;
export declare const VirtualList: typeof WebVirtualList & {
    ItemTransition: typeof ItemTransition;
};
