import { type ReactElement } from 'react';
import { type DateFieldProps } from "./dateFieldTypes.js";
export type { DateFieldProps, DateFieldType } from "./dateFieldTypes.js";
export type { InputState as DateFieldState } from "./inputTypes.js";
export declare function DateField({ type, value, defaultValue, onValueChange, min, max, ...props }: DateFieldProps): ReactElement;
