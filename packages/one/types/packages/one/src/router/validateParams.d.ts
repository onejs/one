import type { StandardSchemaV1 } from "./routeTypes.js";
import type { RouteParams } from "../../../one-route-manifest/src/match.js";
interface ZodLikeSchema<Output = unknown> {
    parse(input: unknown): Output;
    safeParse?(input: unknown): {
        success: true;
        data: Output;
    } | {
        success: false;
        error: unknown;
    };
}
export type ParamValidator<Input = Record<string, unknown>, Output = Input> = StandardSchemaV1<Input, Output> | ZodLikeSchema<Output> | ((input: Input) => Output);
export type InferParamInput<T> = T extends StandardSchemaV1<infer Input, unknown> ? Input : T extends ZodLikeSchema ? Record<string, unknown> : T extends (input: infer Input) => unknown ? Input : never;
export type InferParamOutput<T> = T extends StandardSchemaV1<unknown, infer Output> ? Output : T extends ZodLikeSchema<infer Output> ? Output : T extends (input: never) => infer Output ? Output : never;
export type ValidateRouteProps = {
    params: RouteParams;
    search: RouteParams;
    pathname: string;
    href: string;
};
export type ValidationResult = {
    valid: true;
} | {
    valid: false;
    error: string;
    details?: Record<string, unknown>;
};
export type RouteValidationFn = (props: ValidateRouteProps) => ValidationResult | Promise<ValidationResult> | void | Promise<void>;
export type ValidationState = {
    status: 'idle' | 'validating' | 'error' | 'valid';
    error?: Error;
    lastValidatedHref?: string;
};
export declare class ParamValidationError extends Error {
    readonly params: Record<string, unknown>;
    readonly issues: unknown[];
    readonly routerCode = "VALIDATE_PARAMS";
    constructor(message: string, params: Record<string, unknown>, issues?: unknown[]);
}
export declare class RouteValidationError extends Error {
    readonly details?: Record<string, unknown> | undefined;
    readonly routerCode = "VALIDATE_ROUTE";
    constructor(message: string, details?: Record<string, unknown> | undefined);
}
export declare function validateParams<T extends ParamValidator>(validator: T, input: Record<string, unknown>): InferParamOutput<T>;
export declare function zodParamValidator<T extends ZodLikeSchema>(schema: T): T;
export {};
