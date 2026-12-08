import type { ChangeDetails } from "./primitives/changeDetails.js";
export type RadioGroupValueChangeReason = 'press' | 'keyboard' | 'form-reset';
export type RadioGroupValueChangeDetails = ChangeDetails<RadioGroupValueChangeReason>;
export type RadioGroupState = {
    value: string | undefined;
    disabled: boolean;
    readOnly: boolean;
    required: boolean;
};
export type RadioState = {
    checked: boolean;
    disabled: boolean;
    readOnly: boolean;
    required: boolean;
};
export type RadioGroupOwnProps = {
    value?: string;
    defaultValue?: string;
    onValueChange?: (value: string, details: RadioGroupValueChangeDetails) => void;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    name?: string;
    form?: string;
};
export type RadioOwnProps = {
    value: string;
    disabled?: boolean;
};
export type RadioIndicatorOwnProps = {
    keepMounted?: boolean;
};
