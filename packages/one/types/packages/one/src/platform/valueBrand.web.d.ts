import type { Value } from "./valueContract.js";
export declare const markValue: (value: object) => undefined;
export declare function isValue(input: unknown): input is Value<unknown>;
