import type { CSSProperties, ReactNode } from 'react'

export function ScrollView({
  children,
  horizontal,
  style,
  className,
}: {
  children?: ReactNode
  horizontal?: boolean
  style?: CSSProperties
  className?: string
}) {
  return (
    <div
      className={className}
      style={{
        overflowX: horizontal ? 'auto' : 'hidden',
        overflowY: horizontal ? 'hidden' : 'auto',
        width: '100%',
        height: horizontal ? undefined : '100%',
        ...style,
      }}
    >
      {children}
    </div>
  )
}
