import type { PartProps } from "./parts.js";
import type { ChangeDetails } from "./primitives/changeDetails.js";
export type InputValueChangeReason = 'input' | 'form-reset';
export type InputValueChangeDetails = ChangeDetails<InputValueChangeReason>;
export type InputState = {
    disabled: boolean;
    readOnly: boolean;
    required: boolean;
    focused: boolean;
    filled: boolean;
};
export type InputMode = 'none' | 'text' | 'decimal' | 'numeric' | 'tel' | 'search' | 'email' | 'url';
type EnterKeyHint = 'enter' | 'done' | 'go' | 'next' | 'previous' | 'search' | 'send';
export type TextControlOwnProps = {
    value?: string;
    defaultValue?: string;
    onValueChange?: (value: string, details: InputValueChangeDetails) => void;
    placeholder?: string;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    maxLength?: number;
    inputMode?: InputMode;
    enterKeyHint?: EnterKeyHint;
    autoComplete?: string;
    autoCapitalize?: 'off' | 'none' | 'on' | 'sentences' | 'words' | 'characters';
    autoCorrect?: 'on' | 'off';
    autoFocus?: boolean;
    name?: string;
    form?: string;
};
export type InputOwnProps = TextControlOwnProps & {
    type?: 'text' | 'password' | 'email' | 'url' | 'tel' | 'search' | 'number';
};
type TextAreaOwnProps = TextControlOwnProps & {
    rows?: number;
    onPasteItems?: (event: import("./paste.js").TextAreaPasteEvent) => void;
};
export type ControlProps<Own> = Omit<PartProps<InputState>, keyof Own | 'onChange' | 'children'> & Own;
export type InputProps = ControlProps<InputOwnProps>;
export type TextAreaProps = ControlProps<TextAreaOwnProps>;
export {};
