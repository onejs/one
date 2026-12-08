import type { PartProps } from "./parts.js";
import type { ChangeDetails } from "./primitives/changeDetails.js";
export type SwitchCheckedChangeReason = 'press' | 'form-reset';
export type SwitchCheckedChangeDetails = ChangeDetails<SwitchCheckedChangeReason>;
export type SwitchState = {
    checked: boolean;
    disabled: boolean;
    readOnly: boolean;
    required: boolean;
};
type SwitchOwnProps = {
    checked?: boolean;
    defaultChecked?: boolean;
    onCheckedChange?: (checked: boolean, details: SwitchCheckedChangeDetails) => void;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    name?: string;
    value?: string;
    uncheckedValue?: string;
    form?: string;
};
export type SwitchRootProps = Omit<PartProps<SwitchState>, keyof SwitchOwnProps | 'onChange'> & SwitchOwnProps;
export {};
