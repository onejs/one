import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import { type FocusDirection } from "./primitives/focus.js";
import { type RovingOrientation } from "./primitives/roving.js";
export type FocusScopeState = {
    contain: boolean;
};
export type FocusScopeProps = PartProps<FocusScopeState> & {
    contain?: boolean;
    restore?: boolean;
    autoFocus?: boolean;
};
export declare function Scope({ contain, restore, autoFocus, ...props }: FocusScopeProps): ReactElement;
export type FocusGroupState = {
    orientation: RovingOrientation;
};
export type FocusGroupProps = PartProps<FocusGroupState> & {
    orientation?: RovingOrientation;
    loop?: boolean;
};
export declare function Group({ orientation, loop, ...props }: FocusGroupProps): ReactElement;
export type FocusItemState = {
    disabled: boolean;
};
export type FocusItemProps = PartProps<FocusItemState> & {
    disabled?: boolean;
};
export declare function Item({ disabled, ...props }: FocusItemProps): ReactElement;
export declare function move(direction: FocusDirection, { within, loop, }?: {
    within?: {
        current: HTMLElement | null;
    };
    loop?: boolean;
}): HTMLElement | null;
