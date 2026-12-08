import { type PartProps } from "./parts.js";
import type { ReactElement } from 'react';
type ButtonState = {
    disabled: boolean;
};
export type ButtonProps = PartProps<ButtonState> & {
    disabled?: boolean;
    focusableWhenDisabled?: boolean;
    nativeButton?: boolean;
};
export declare function Button({ disabled, focusableWhenDisabled, nativeButton, ...props }: ButtonProps): ReactElement;
export {};
