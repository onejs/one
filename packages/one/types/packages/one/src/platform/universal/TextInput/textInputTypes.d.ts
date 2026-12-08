import type { ColorValue, StyleProp, TextStyle, ViewStyle } from "../../../style/nativeStyleTypes.js";
import type { NativeState } from "../../syncNativeState.js";
import type { WebViewProps } from "../../viewAttributes.js";
export type TextInputChangeEvent = {
    target: {
        value: string;
    };
    currentTarget: {
        value: string;
    };
};
export declare function textInputChangeEvent(value: string): TextInputChangeEvent;
export type TextInputSelection = {
    start: number;
    end?: number;
};
export type TextInputRef = {
    focus: () => void;
    blur: () => void;
    clear: () => void;
    isFocused: () => boolean;
    setSelection: (start: number, end?: number) => Promise<void>;
};
export type TextInputProps = Omit<WebViewProps, 'style' | 'children' | 'hitSlop'> & {
    value?: NativeState<string>;
    defaultValue?: string;
    onChange?: (event: TextInputChangeEvent) => void;
    placeholder?: string;
    autoFocus?: boolean;
    readOnly?: boolean;
    multiline?: boolean;
    rows?: number;
    maxLength?: number;
    type?: 'text' | 'password';
    inputMode?: 'decimal' | 'email' | 'none' | 'numeric' | 'search' | 'tel' | 'text' | 'url';
    autoCapitalize?: 'none' | 'sentences' | 'words' | 'characters';
    autoCorrect?: boolean;
    autoComplete?: string;
    enterKeyHint?: 'enter' | 'done' | 'go' | 'next' | 'previous' | 'search' | 'send';
    onSubmit?: (text: string) => void;
    onFocus?: () => void;
    onBlur?: () => void;
    onContentSizeChange?: (size: {
        width: number;
        height: number;
    }) => void;
    onSelectionChange?: (selection: {
        start: number;
        end: number;
    }) => void;
    selection?: NativeState<TextInputSelection>;
    selectTextOnFocus?: boolean;
    selectionColor?: ColorValue;
    selectionHandleColor?: ColorValue;
    cursorColor?: ColorValue;
    caretHidden?: boolean;
    textAlign?: 'auto' | 'left' | 'right' | 'center' | 'justify';
    textStyle?: StyleProp<TextStyle>;
    style?: StyleProp<ViewStyle>;
    underlineColorAndroid?: ColorValue;
};
