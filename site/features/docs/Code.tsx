import type { HTMLAttributes } from 'react'

export function Code({
  colored,
  allowMultiline,
  className,
  style,
  ...props
}: HTMLAttributes<HTMLElement> & {
  colored?: boolean
  allowMultiline?: boolean
}) {
  const cls = ['docs-code-plain', colored && 'is-colored', className]
    .filter(Boolean)
    .join(' ')
  return (
    <code
      {...props}
      className={cls}
      style={allowMultiline ? { whiteSpace: 'normal', ...style } : style}
    />
  )
}

export function CodeInline({
  className,
  ...props
}: HTMLAttributes<HTMLElement>) {
  return (
    <code
      {...props}
      className={className ? `docs-code-inline ${className}` : 'docs-code-inline'}
    />
  )
}
