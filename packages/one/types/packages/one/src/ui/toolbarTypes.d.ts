import type { Orientation } from "./primitives/roving.js";
export type ToolbarState = {
    disabled: boolean;
    orientation: Orientation;
};
export type ToolbarItemState = ToolbarState & {
    focusable: boolean;
};
export type ToolbarRootOwnProps = {
    orientation?: Orientation;
    disabled?: boolean;
    loopFocus?: boolean;
};
export type ToolbarItemOwnProps = {
    disabled?: boolean;
    focusableWhenDisabled?: boolean;
};
export type ToolbarGroupOwnProps = {
    disabled?: boolean;
};
