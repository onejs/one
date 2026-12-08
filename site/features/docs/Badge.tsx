import type { CSSProperties, ReactNode } from 'react'

export type BadgeVariant = 'red' | 'blue' | 'green' | 'purple' | 'pink' | 'orange'

export function Badge({
  variant = 'blue',
  children,
  style,
}: {
  variant?: BadgeVariant
  children?: ReactNode
  style?: CSSProperties
}) {
  return (
    <span className={`docs-badge docs-badge-${variant}`} style={style}>
      {children}
    </span>
  )
}
