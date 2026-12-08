export type ContextMenuItem = {
  id?: string
  title: string
  subtitle?: string
  systemImage?: string
  attributes?: readonly string[]
  state?: 'on' | 'off' | 'mixed'
  inline?: boolean
  children?: readonly ContextMenuItem[]
}
