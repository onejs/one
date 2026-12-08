import { type PartProps } from "./parts.js";
import type { FormOwnProps, FormValues } from "./fieldTypes.js";
import type { ReactElement } from 'react';
export type { FormActions, FormErrors, FormSubmitDetails, FormValidationMode, FormValues, } from "./fieldTypes.js";
type FormState = Record<string, never>;
export type FormRootProps<Values extends FormValues = FormValues> = Omit<PartProps<FormState>, keyof FormOwnProps> & FormOwnProps<Values>;
export declare function Root<Values extends FormValues = FormValues>(props: FormRootProps<Values>): ReactElement;
export declare function Submit(props: PartProps<FormState>): ReactElement;
