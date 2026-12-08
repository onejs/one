import { type Ref } from 'react';
import type { TextInputProps, TextInputRef } from "./textInputTypes.js";
export declare function TextInput({ ref, value, onChange, placeholder, autoFocus, readOnly, multiline, autoCapitalize, autoCorrect, autoComplete, inputMode, enterKeyHint, onSubmit, onFocus, onBlur, onContentSizeChange, onSelectionChange, selection, selectTextOnFocus, defaultValue, rows, style, textStyle, type, maxLength, caretHidden, selectionColor, cursorColor, textAlign, ...props }: TextInputProps & {
    ref?: Ref<TextInputRef>;
}): import("react").JSX.Element;
