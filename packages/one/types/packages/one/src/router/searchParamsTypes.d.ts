import type { StandardSchemaV1 } from "./routeTypes.js";
type Scalar = string | number | boolean;
export type SearchValue = Scalar | readonly Scalar[];
type UpdateValue<Output, Input> = NonNullable<Output> extends SearchValue ? Output | null | undefined : Input;
export type SearchParamsUpdate<Schema extends StandardSchemaV1> = {
    [Key in keyof StandardSchemaV1.InferOutput<Schema>]?: UpdateValue<StandardSchemaV1.InferOutput<Schema>[Key], Key extends keyof StandardSchemaV1.InferInput<Schema> ? StandardSchemaV1.InferInput<Schema>[Key] : never>;
};
export type SearchParamsUpdateOptions = {
    replace?: boolean;
};
export type SearchParamsOptions = {
    global?: boolean;
};
export type UseSearchParamsSchemaResult<Schema extends StandardSchemaV1> = readonly [
    StandardSchemaV1.InferOutput<Schema>,
    (update: SearchParamsUpdate<Schema>, options?: SearchParamsUpdateOptions) => void
];
export {};
