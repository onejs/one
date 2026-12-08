import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import { type RovingGroup } from "./primitives/roving.js";
import type { RadioGroupOwnProps, RadioGroupState, RadioGroupValueChangeReason } from "./radioTypes.js";
export type { RadioGroupState, RadioGroupValueChangeDetails, RadioGroupValueChangeReason, } from "./radioTypes.js";
export type RadioGroupProps = Omit<PartProps<RadioGroupState>, keyof RadioGroupOwnProps | 'onChange'> & RadioGroupOwnProps;
type RadioEntry = {
    value: string;
    button: () => HTMLElement | null;
};
export type RadioGroupContextValue = {
    state: RadioGroupState;
    name: string | undefined;
    form: string | undefined;
    radios: Map<HTMLInputElement, RadioEntry>;
    roving: RovingGroup;
    select: (value: string, reason: RadioGroupValueChangeReason, event?: Event) => void;
};
export declare const RadioGroupContext: import("react").Context<RadioGroupContextValue | null>;
export declare function RadioGroup({ value: valueProp, defaultValue, onValueChange, disabled: disabledProp, readOnly, required, name: nameProp, form, ...props }: RadioGroupProps): ReactElement;
