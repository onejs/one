import type { ControlProps, InputValueChangeDetails, TextControlOwnProps } from "./inputTypes.js";
export type DateFieldType = 'date' | 'time' | 'datetime-local';
type DateFieldOwnProps = {
    type?: DateFieldType;
    value?: Date | null;
    defaultValue?: Date | null;
    onValueChange?: (value: Date | null, details: InputValueChangeDetails) => void;
    min?: Date;
    max?: Date;
    disabled?: boolean;
    readOnly?: boolean;
    required?: boolean;
    name?: string;
    form?: string;
};
export type DateFieldProps = Omit<ControlProps<DateFieldOwnProps>, Exclude<keyof TextControlOwnProps, keyof DateFieldOwnProps>> & DateFieldOwnProps;
export declare function formatDateValue(date: Date | null | undefined, type: DateFieldType): string;
export {};
