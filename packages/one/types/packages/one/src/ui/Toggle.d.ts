import { type ReactElement } from 'react';
import type { ToggleGroupProps, ToggleProps } from "./toggleTypes.js";
export type { ToggleChangeDetails, ToggleChangeReason, ToggleGroupProps, ToggleGroupState, ToggleProps, ToggleState, } from "./toggleTypes.js";
export declare function Toggle({ value: valueProp, pressed: pressedProp, defaultPressed, onPressedChange, disabled: disabledProp, children, ...props }: ToggleProps): ReactElement;
export declare function ToggleGroup({ value: valueProp, defaultValue, onValueChange, multiple, disabled, orientation, loopFocus, ...props }: ToggleGroupProps): ReactElement;
