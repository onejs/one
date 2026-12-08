import type { Value } from './valueContract'

// its own module so a renderer that checks props for values never loads the
// value engine; only values that engine creates are marked
const values = new WeakSet<object>()

export const markValue = (value: object) => void values.add(value)

export function isValue(input: unknown): input is Value<unknown> {
  return typeof input === 'object' && input !== null && values.has(input)
}
