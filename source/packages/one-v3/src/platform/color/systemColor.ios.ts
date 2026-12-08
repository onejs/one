import { systemColorPalette } from './systemColorPalette'

export const systemColor = systemColorPalette((keyword) => keyword)

const roles = new Map(
  Object.entries(systemColor).map(([role, keyword]) => [keyword, role]),
)

export function systemColorRole(value: unknown) {
  return typeof value === 'string' ? roles.get(value.toLowerCase()) : undefined
}
