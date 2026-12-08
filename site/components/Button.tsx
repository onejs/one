import { style } from 'one'
import type { HTMLAttributes } from 'react'

const buttonBase = style({
  display: 'inline-flex',
  flexDirection: 'row',
  alignItems: 'center',
  justifyContent: 'center',
  cursor: 'pointer',
  textDecoration: 'none',
  borderRadius: 999,
  borderWidth: 0,
  transition: 'background-color 140ms ease, opacity 140ms ease',
})

const variantDefault = style({
  backgroundColor: {
    default: 'var(--color2)',
    hover: 'var(--color3)',
    active: 'var(--color4)',
  },
})

const variantSolid = style({
  backgroundColor: {
    default: 'var(--button-solid)',
    hover: 'var(--button-solid-hover)',
    active: 'var(--button-solid-press)',
  },
})

const variantGhost = style({
  backgroundColor: {
    default: 'var(--button-ghost)',
    hover: 'var(--button-ghost-hover)',
    active: 'var(--button-ghost-press)',
  },
})

const variantStyles = {
  default: variantDefault,
  solid: variantSolid,
  ghost: variantGhost,
} as const

const size3 = style({ paddingInline: 14, height: 36 })
const size4 = style({ paddingInline: 18, height: 42 })
const size5 = style({ paddingInline: 24, height: 50 })
const size6 = style({ paddingInline: 26, height: 60 })

const sizeStyles = {
  '3': size3,
  '4': size4,
  '5': size5,
  '6': size6,
} as const

export function Button({
  size = '4',
  variant = 'default',
  className,
  children,
  ...props
}: HTMLAttributes<HTMLSpanElement> & {
  size?: keyof typeof sizeStyles
  variant?: keyof typeof variantStyles
}) {
  const s = style(buttonBase, variantStyles[variant], sizeStyles[size])
  return (
    <span
      {...props}
      className={[s.className, 'text-underline-none', className].filter(Boolean).join(' ')}
    >
      {children}
    </span>
  )
}
