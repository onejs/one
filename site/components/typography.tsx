import { style } from 'one'
import type { HTMLAttributes } from 'react'

const prettyTextStyle = style({
  margin: 0,
  textWrap: 'balance',
  wordWrap: 'normal',
  color: 'var(--color11)',
  fontSize: 18,
  lineHeight: '28px',
})

export function PrettyText({
  className,
  ...props
}: HTMLAttributes<HTMLParagraphElement>) {
  return (
    <p
      {...props}
      className={className ? `${prettyTextStyle.className} ${className}` : prettyTextStyle.className}
    />
  )
}
