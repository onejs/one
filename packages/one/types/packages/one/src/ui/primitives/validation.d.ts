export type FormValues = Record<string, unknown>;
export type ValidationMode = 'onSubmit' | 'onBlur' | 'onChange';
export type ValidationResult = string | string[] | null | void;
type StandardSchemaIssue = {
    message: string;
    path?: ReadonlyArray<PropertyKey | {
        key: PropertyKey;
    }>;
};
type SchemaResult = {
    value: unknown;
    issues?: undefined;
} | {
    issues: ReadonlyArray<StandardSchemaIssue>;
};
export type StandardSchemaV1 = {
    readonly '~standard': {
        readonly version: 1;
        readonly vendor: string;
        readonly validate: (value: unknown) => SchemaResult | Promise<SchemaResult>;
    };
};
export type Validator = ((value: unknown, formValues: FormValues) => ValidationResult | Promise<ValidationResult>) | StandardSchemaV1;
export type ValidityFlags = {
    badInput: boolean;
    customError: boolean;
    patternMismatch: boolean;
    rangeOverflow: boolean;
    rangeUnderflow: boolean;
    stepMismatch: boolean;
    tooLong: boolean;
    tooShort: boolean;
    typeMismatch: boolean;
    valueMissing: boolean;
    valid: boolean | null;
};
export type ValidityData = {
    state: ValidityFlags;
    error: string;
    errors: string[];
    value: unknown;
    initialValue: unknown;
};
export declare function validityFlags(valid?: boolean | null): ValidityFlags;
type ValidatableInput = {
    disabled?: boolean;
    validity: Readonly<ValidityFlags & {
        valid: boolean;
    }>;
    validationMessage: string;
    setCustomValidity: (message: string) => void;
};
export declare function isValidatable(input: unknown): input is ValidatableInput;
export declare function nativeValidity(input: ValidatableInput, showValueMissing: boolean): ValidityFlags;
export declare function isFilled(value: unknown): boolean;
export declare function validatesOnChange(mode: ValidationMode, submitAttempted: boolean): boolean;
export declare function runValidator(validator: Validator, value: unknown, formValues: FormValues): string[] | Promise<string[]>;
export declare function validationCommitter<Value>(): {
    invalidate(): void;
    run(value: Value | PromiseLike<Value>, commit: (value: Value) => void): Promise<void> | undefined;
};
export {};
