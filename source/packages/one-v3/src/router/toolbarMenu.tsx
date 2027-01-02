import type { HeaderItem } from './uikitStackTypes'

// only linux has a native menu to draw here
export function ToolbarMenu(_props: { item: Extract<HeaderItem, { type: 'menu' }> }) {
  return null
}
