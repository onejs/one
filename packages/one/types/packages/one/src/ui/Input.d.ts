import { type ReactElement } from 'react';
import type { ControlProps, InputProps, TextAreaProps, TextControlOwnProps } from "./inputTypes.js";
export type { ControlProps, InputProps, InputState, TextAreaProps, InputValueChangeDetails, InputValueChangeReason, } from "./inputTypes.js";
export declare function useTextControl(tag: 'input' | 'textarea', { value, defaultValue, onValueChange, disabled: disabledProp, readOnly, required, name: nameProp, ref: callerRef, ...props }: ControlProps<TextControlOwnProps>): import("react").JSX.Element;
export declare function Input(props: InputProps): ReactElement;
export declare function TextArea(props: TextAreaProps): ReactElement;
