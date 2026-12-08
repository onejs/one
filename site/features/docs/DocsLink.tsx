'use client'

import { Link } from 'one'
import type { AnchorHTMLAttributes, ReactNode } from 'react'

export function DocsLink({
  href = '',
  children,
  ...props
}: AnchorHTMLAttributes<HTMLAnchorElement> & { children?: ReactNode }) {
  return (
    <Link href={href as any} {...props}>
      {children}
    </Link>
  )
}
