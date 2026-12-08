import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import type { SwitchRootProps, SwitchState } from "./switchTypes.js";
export type { SwitchCheckedChangeDetails, SwitchCheckedChangeReason, SwitchRootProps, SwitchState, } from "./switchTypes.js";
export declare function Root({ checked, defaultChecked, onCheckedChange, disabled, readOnly, required, name, value, uncheckedValue, form, children, ...props }: SwitchRootProps): ReactElement;
export declare function Thumb(props: PartProps<SwitchState>): ReactElement;
