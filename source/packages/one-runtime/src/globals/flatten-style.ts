type StyleInput<T> = T | readonly StyleInput<T>[] | false | '' | null | void

export function flattenStyleObject<T extends object>(style: StyleInput<T>): T | undefined
export function flattenStyleObject(style: unknown): object | undefined
export function flattenStyleObject(style: unknown): object | undefined {
  if (style === null || typeof style !== 'object') return undefined
  if (!Array.isArray(style)) return style
  const merged = {}
  for (const item of style) Object.assign(merged, flattenStyleObject(item))
  return merged
}
