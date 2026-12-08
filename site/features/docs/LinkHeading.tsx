import type { AnchorHTMLAttributes } from 'react'
import { Link2 } from '~/components/icons'

export const LinkHeading = ({
  id,
  children,
  className,
  ...props
}: { id?: string } & AnchorHTMLAttributes<HTMLAnchorElement>) => (
  <a
    {...props}
    className={['docs-h3-link', 'text-underline-none', className]
      .filter(Boolean)
      .join(' ')}
    href={id ? `#${id}` : undefined}
    id={id}
    data-id={id}
  >
    {children}
    <span style={{ opacity: 0.3, display: 'inline-flex' }}>
      <Link2 size={16} color="var(--color)" aria-hidden />
    </span>
  </a>
)
