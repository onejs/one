import type { ChangeDetails } from "./primitives/changeDetails.js";
export type CheckboxCheckedChangeReason = 'press' | 'form-reset';
export type CheckboxCheckedChangeDetails = ChangeDetails<CheckboxCheckedChangeReason>;
export type CheckboxState = {
    checked: boolean;
    indeterminate: boolean;
    disabled: boolean;
    readOnly: boolean;
    required: boolean;
};
export type CheckboxOwnProps = {
    checked?: boolean;
    defaultChecked?: boolean;
    onCheckedChange?: (checked: boolean, details: CheckboxCheckedChangeDetails) => void;
    indeterminate?: boolean;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    name?: string;
    value?: string;
    uncheckedValue?: string;
    form?: string;
};
export type CheckboxIndicatorOwnProps = {
    keepMounted?: boolean;
};
