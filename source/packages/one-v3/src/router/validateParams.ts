import type { StandardSchemaV1 } from './routeTypes'
import type { RouteParams } from '@one/route-manifest/match'

interface ZodLikeSchema<Output = unknown> {
  parse(input: unknown): Output
  safeParse?(
    input: unknown,
  ): { success: true; data: Output } | { success: false; error: unknown }
}

export type ParamValidator<Input = Record<string, unknown>, Output = Input> =
  | StandardSchemaV1<Input, Output>
  | ZodLikeSchema<Output>
  | ((input: Input) => Output)

export type InferParamInput<T> =
  T extends StandardSchemaV1<infer Input, unknown>
    ? Input
    : T extends ZodLikeSchema
      ? Record<string, unknown>
      : T extends (input: infer Input) => unknown
        ? Input
        : never

export type InferParamOutput<T> =
  T extends StandardSchemaV1<unknown, infer Output>
    ? Output
    : T extends ZodLikeSchema<infer Output>
      ? Output
      : T extends (input: never) => infer Output
        ? Output
        : never

export type ValidateRouteProps = {
  params: RouteParams
  search: RouteParams
  pathname: string
  href: string
}

export type ValidationResult =
  | { valid: true }
  | { valid: false; error: string; details?: Record<string, unknown> }

export type RouteValidationFn = (
  props: ValidateRouteProps,
) => ValidationResult | Promise<ValidationResult> | void | Promise<void>

export type ValidationState = {
  status: 'idle' | 'validating' | 'error' | 'valid'
  error?: Error
  lastValidatedHref?: string
}

export class ParamValidationError extends Error {
  readonly routerCode = 'VALIDATE_PARAMS'

  constructor(
    message: string,
    readonly params: Record<string, unknown>,
    readonly issues: unknown[] = [],
  ) {
    super(message)
    this.name = 'ParamValidationError'
  }
}

export class RouteValidationError extends Error {
  readonly routerCode = 'VALIDATE_ROUTE'

  constructor(
    message: string,
    readonly details?: Record<string, unknown>,
  ) {
    super(message)
    this.name = 'RouteValidationError'
  }
}

export function validateParams<T extends ParamValidator>(
  validator: T,
  input: Record<string, unknown>,
): InferParamOutput<T>
export function validateParams(
  validator: ParamValidator<Record<string, unknown>, unknown>,
  input: Record<string, unknown>,
): unknown {
  const message = 'Route param validation failed'
  if ('~standard' in validator) {
    const { validate, vendor } = validator['~standard']
    const result = validate(input)
    if ('then' in result)
      throw new TypeError(
        `This ${vendor} schema validates asynchronously. One reads and validates the URL synchronously, so use a synchronous schema.`,
      )
    if (result.issues) throw new ParamValidationError(message, input, [...result.issues])
    return result.value
  }
  if (typeof validator !== 'function' && validator.safeParse) {
    const result = validator.safeParse(input)
    if (!result.success) throw new ParamValidationError(message, input, [result.error])
    return result.data
  }
  try {
    return typeof validator === 'function' ? validator(input) : validator.parse(input)
  } catch (error) {
    throw new ParamValidationError(message, input, [error])
  }
}

export function zodParamValidator<T extends ZodLikeSchema>(schema: T): T {
  return schema
}
