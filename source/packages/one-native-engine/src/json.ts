export function jsonObject(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

export function parseJsonObject(text: string): Record<string, unknown> | undefined {
  let value: unknown
  try {
    value = JSON.parse(text)
  } catch {
    return undefined
  }
  return jsonObject(value) ? value : undefined
}

export function jsonArray<T>(
  value: unknown,
  isItem: (item: unknown) => item is T,
): value is T[] {
  return Array.isArray(value) && value.every(isItem)
}

export function jsonRecord<T>(
  value: unknown,
  isItem: (item: unknown) => item is T,
): value is Record<string, T> {
  return jsonObject(value) && Object.values(value).every(isItem)
}

export function jsonString(value: unknown): value is string {
  return typeof value === 'string'
}

export function jsonOneOf<const T extends string>(values: readonly T[]) {
  return (value: unknown): value is T => values.some((candidate) => candidate === value)
}

export function jsonPattern(pattern: RegExp) {
  return (value: unknown): value is string =>
    typeof value === 'string' && pattern.test(value)
}

export function jsonCount(value: unknown): value is number {
  return typeof value === 'number' && Number.isInteger(value) && value >= 0
}

export function jsonOptional<T>(value: unknown, isValue: (item: unknown) => item is T) {
  return value === undefined || isValue(value)
}
