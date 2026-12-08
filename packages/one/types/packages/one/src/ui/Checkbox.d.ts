import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import type { CheckboxIndicatorOwnProps, CheckboxOwnProps, CheckboxState } from "./checkboxTypes.js";
export type { CheckboxCheckedChangeDetails, CheckboxCheckedChangeReason, CheckboxState, } from "./checkboxTypes.js";
export type CheckboxRootProps = Omit<PartProps<CheckboxState>, keyof CheckboxOwnProps | 'onChange'> & CheckboxOwnProps;
export type CheckboxIndicatorProps = PartProps<CheckboxState> & CheckboxIndicatorOwnProps;
export declare function Root({ checked, defaultChecked, onCheckedChange, indeterminate, disabled, readOnly, required, name, value, uncheckedValue, form, children, ...props }: CheckboxRootProps): ReactElement;
export declare function Indicator({ keepMounted, ...props }: CheckboxIndicatorProps): ReactElement | null;
