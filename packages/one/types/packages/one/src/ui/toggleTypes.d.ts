import type { PartProps } from "./parts.js";
import type { ChangeDetails } from "./primitives/changeDetails.js";
import type { Orientation } from "./primitives/roving.js";
export type ToggleChangeReason = 'press';
export type ToggleChangeDetails = ChangeDetails<ToggleChangeReason>;
export type ToggleState = {
    pressed: boolean;
    disabled: boolean;
};
export type ToggleGroupState = {
    value: string[];
    disabled: boolean;
    multiple: boolean;
    orientation: Orientation;
};
type ToggleOwnProps = {
    value?: string;
    pressed?: boolean;
    defaultPressed?: boolean;
    onPressedChange?: (pressed: boolean, details: ToggleChangeDetails) => void;
    disabled?: boolean;
};
type ToggleGroupOwnProps = {
    value?: string[];
    defaultValue?: string[];
    onValueChange?: (value: string[], details: ToggleChangeDetails) => void;
    multiple?: boolean;
    disabled?: boolean;
    orientation?: Orientation;
    loopFocus?: boolean;
};
export type ToggleProps = Omit<PartProps<ToggleState>, keyof ToggleOwnProps> & ToggleOwnProps;
export type ToggleGroupProps = Omit<PartProps<ToggleGroupState>, keyof ToggleGroupOwnProps> & ToggleGroupOwnProps;
export {};
