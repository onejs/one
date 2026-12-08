import { type ReactNode } from 'react';
import type { Orientation } from "./primitives/roving.js";
export type GroupState = {
    orientation: Orientation;
    disabled: boolean;
};
export type GroupItemState = GroupState & {
    first: boolean;
    last: boolean;
};
export type GroupRootOwnProps = {
    orientation?: Orientation;
    disabled?: boolean;
};
export type GroupItemOwnProps = {
    forcePlacement?: 'first' | 'center' | 'last';
};
export declare const GroupContext: import("react").Context<GroupState | null>;
export declare function placeChildren(children: ReactNode): import("react").JSX.Element[];
export declare function useGroupItem({ forcePlacement }: GroupItemOwnProps): GroupItemState;
