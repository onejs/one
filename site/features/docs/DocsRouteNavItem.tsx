import { Link, style } from 'one'
import { createElement } from 'react'
import { ExternalIcon } from '~/features/icons/ExternalIcon'
import { row } from '~/features/site/styles'
import type { NavItemProps } from './types'

const itemRow = style(row, {
  alignItems: 'center',
  justifyContent: 'flex-start',
  paddingInline: 11,
  paddingBlock: 6,
  position: 'relative',
  borderRadius: 8,
  backgroundColor: { default: 'transparent', hover: 'var(--background02)', active: 'var(--background04)' },
  transition: 'background-color 120ms ease',
})

const itemRowActive = style(itemRow, {
  backgroundColor: 'var(--color2)',
})

const itemRowRailed = style(itemRow, {
  paddingInline: 11,
})

const itemRowRailedActive = style(itemRowRailed, {
  backgroundColor: 'var(--color2)',
})

const labelBase = style({
  fontSize: 13.5,
  lineHeight: '19px',
  color: { default: 'var(--color10)', hover: 'var(--color12)' },
  cursor: 'pointer',
  userSelect: 'none',
  width: '100%',
  transition: 'color 120ms ease',
})

const labelActive = style(labelBase, {
  fontWeight: 600,
  color: 'var(--color12)',
})

const wipTag = style({
  fontSize: 11,
  lineHeight: '14px',
  paddingInline: 7,
  paddingBlock: 2,
  backgroundColor: 'var(--background)',
  borderRadius: 7,
})

export const DocsRouteNavItem = function DocsRouteNavItem({
  children,
  active,
  href,
  icon,
  pending,
  inMenu,
  railed,
  external,
}: NavItemProps & {
  icon?: any
  inMenu?: boolean
  railed?: boolean
  index: number
}) {
  const isExternal = external || href.startsWith('http')

  const rowStyle = railed
    ? active
      ? itemRowRailedActive
      : itemRowRailed
    : active
      ? itemRowActive
      : itemRow

  return (
    <Link
      className="text-underline-none"
      {...(isExternal ? { target: '_blank', rel: 'noopener noreferrer' } : {})}
      href={href as any}
    >
      <div
        className={`${rowStyle.className} docs-nav-item`}
        style={{
          opacity: pending ? 0.25 : 1,
          pointerEvents: pending ? 'none' : undefined,
        }}
      >
        <span {...(active ? labelActive : labelBase)}>
          {children}
          {!!icon && (
            <>
              &nbsp;
              {createElement(icon, { size: 12 })}
            </>
          )}
        </span>
        {isExternal && (
          <span style={{ opacity: 0.5, display: 'inline-flex', marginLeft: 7 }}>
            <ExternalIcon />
          </span>
        )}
        {pending ? (
          <>
            <span style={{ flex: 1 }} />
            <span {...wipTag}>WIP</span>
          </>
        ) : null}
      </div>
    </Link>
  )
}
