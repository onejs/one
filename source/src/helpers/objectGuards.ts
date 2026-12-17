// one owner so the same predicate is not respelled per file.

// a plain object: arrays and null are excluded.
export function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

// a plain object whose every value is a string.
export function isStringRecord(value: unknown): value is Record<string, string> {
  return isRecord(value) && Object.values(value).every((item) => typeof item === 'string')
}

// any non-null object, arrays included. use isRecord unless arrays must pass.
export function isObjectLike(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

export function isOneOf<const T>(value: unknown, options: readonly T[]): value is T {
  return options.some((option) => option === value)
}

export function recordOf(value: unknown): Record<string, unknown> | null {
  return isRecord(value) ? Object.fromEntries(Object.entries(value)) : null
}

export function stringField(body: Record<string, unknown>, key: string): string {
  const value = body[key]
  return typeof value === 'string' ? value : ''
}

// a record's non-empty string field, or a thrown error naming `${context}.${key}`
export function requiredString(
  record: Record<string, unknown>,
  key: string,
  context: string,
): string {
  const value = record[key]
  if (typeof value !== 'string' || value.length === 0) {
    throw new Error(`${context}.${key} must be a non-empty string`)
  }
  return value
}

export function expectRecord(value: unknown, context: string): Record<string, unknown> {
  if (!isRecord(value)) throw new Error(`${context} must be an object`)
  return value
}

export function expectString(
  record: Record<string, unknown>,
  key: string,
  context: string,
): string {
  const value = record[key]
  if (typeof value !== 'string') throw new Error(`${context}.${key} must be a string`)
  return value
}

export function expectNullableString(
  record: Record<string, unknown>,
  key: string,
  context: string,
): string | null {
  const value = record[key]
  if (value !== null && typeof value !== 'string') {
    throw new Error(`${context}.${key} must be a string or null`)
  }
  return value
}

export function expectNumber(
  record: Record<string, unknown>,
  key: string,
  context: string,
): number {
  const value = record[key]
  if (typeof value !== 'number' || !Number.isFinite(value)) {
    throw new Error(`${context}.${key} must be a number`)
  }
  return value
}

export function expectOptionalNumber(
  record: Record<string, unknown>,
  key: string,
  context: string,
): number | undefined {
  const value = record[key]
  if (value === undefined) return undefined
  if (typeof value !== 'number' || !Number.isFinite(value)) {
    throw new Error(`${context}.${key} must be a number`)
  }
  return value
}

export function expectArray(
  record: Record<string, unknown>,
  key: string,
  context: string,
): unknown[] {
  const value = record[key]
  if (!Array.isArray(value)) throw new Error(`${context}.${key} must be an array`)
  return value
}

type JsonFieldKind = 'string' | 'number' | 'boolean'
type JsonFieldValue<K extends JsonFieldKind> = K extends 'string'
  ? string
  : K extends 'number'
    ? number
    : boolean

function hasJsonFieldKind<K extends JsonFieldKind>(
  value: unknown,
  kind: K,
): value is JsonFieldValue<K> {
  return typeof value === kind
}

// the named fields of a json object: a field keeps its value when the value has
// the declared kind and reads as undefined otherwise, as does every field of a
// value that is not an object
export function jsonFieldsOf<const S extends Record<string, JsonFieldKind>>(
  value: unknown,
  shape: S,
): { [K in keyof S]?: JsonFieldValue<S[K]> } {
  const record = isRecord(value) ? value : {}
  const fields: { [K in keyof S]?: JsonFieldValue<S[K]> } = {}
  for (const key in shape) {
    const field = record[key]
    if (hasJsonFieldKind(field, shape[key])) fields[key] = field
  }
  return fields
}
