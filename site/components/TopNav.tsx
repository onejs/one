'use client'

import { Link, style } from 'one'
import { useContext } from 'react'
import { Search } from '~/components/icons'
import { OneWordmark } from '~/features/brand/Logo'
import { DocsSectionTabs } from '~/features/docs/DocsSectionTabs'
import { SearchContext } from '~/features/search/SearchContext'
import { HeaderMenu } from '~/features/site/HeaderMenu'
import { row } from '~/features/site/styles'
import { ToggleThemeButton } from '~/features/theme/ThemeToggleButton'

const navShell = style({
  position: 'sticky',
  top: 0,
  zIndex: 90_000,
  width: '100%',
  borderBottomWidth: 1,
  borderBottomStyle: 'solid',
  borderBottomColor: 'var(--borderColor)',
})

const navInner = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  width: '100%',
  maxWidth: 1320,
  height: 56,
  marginInline: 'auto',
  paddingInline: { default: 24, sm: 16 },
  gap: 16,
})

const logoWrap = style(row, {
  alignItems: 'center',
  gap: 10,
  flexShrink: 0,
})

const alphaBadge = style({
  fontFamily: 'var(--font-mono)',
  fontSize: 11,
  lineHeight: '14px',
  letterSpacing: -0.3,
  paddingBlock: 2,
  paddingInline: 8,
  borderRadius: 999,
  backgroundColor: 'var(--orange7)',
  color: 'var(--orange11)',
})

const centerTabs = style({
  display: { default: 'flex', sm: 'none' },
  alignItems: 'center',
  justifyContent: 'center',
})

const actionsRow = style(row, {
  alignItems: 'center',
  justifyContent: 'flex-end',
  gap: 6,
  flexShrink: 0,
})

const searchBarButton = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 10,
  height: 32,
  paddingInline: 11,
  minWidth: { default: 168, md: 136, sm: 32 },
  backgroundColor: {
    default: 'rgba(0, 0, 0, 0.045)',
    hover: 'rgba(0, 0, 0, 0.075)',
  },
  borderWidth: 0,
  borderRadius: 999,
  cursor: 'pointer',
  color: 'var(--color11)',
  transition: 'background-color 140ms ease',
})

const searchPlaceholder = style({
  fontSize: 13,
  lineHeight: '18px',
  color: 'var(--color10)',
  display: { default: 'inline', sm: 'none' },
})

const searchKbd = style({
  fontSize: 11,
  lineHeight: '16px',
  fontFamily: 'var(--font-mono)',
  fontWeight: 500,
  paddingInline: 5,
  paddingBlock: 1,
  borderRadius: 5,
  color: 'var(--color10)',
  backgroundColor: 'rgba(0, 0, 0, 0.06)',
  display: { default: 'inline-block', sm: 'none' },
})

const mobileMenuWrap = style({
  display: { default: 'inline-flex', gtMd: 'none' },
  alignItems: 'center',
})

export const AlphaBadge = () => (
  <Link
    href="/docs/status"
    aria-label="Alpha: see the status of each platform"
    {...alphaBadge}
    className={`${alphaBadge.className} text-underline-none`}
  >
    Alpha
  </Link>
)

export const TopNav = () => {
  const { onOpen } = useContext(SearchContext)

  return (
    <header className={`${navShell.className} site-top-nav`}>
      <div {...navInner}>
        <div {...logoWrap}>
          <Link href="/" aria-label="One home" className="text-underline-none">
            <div style={{ display: 'flex', alignItems: 'center' }}>
              <OneWordmark height={22} />
            </div>
          </Link>
          <AlphaBadge />
        </div>

        <div {...centerTabs}>
          <DocsSectionTabs />
        </div>

        <div {...actionsRow}>
          <button
            type="button"
            className={`${searchBarButton.className} docs-search-pill`}
            onClick={onOpen}
            aria-label="Search documentation"
          >
            <span style={{ display: 'inline-flex', alignItems: 'center', gap: 6 }}>
              <Search width={14} height={14} color="var(--color10)" strokeWidth={2} />
              <span {...searchPlaceholder}>Search</span>
            </span>
            <kbd {...searchKbd} className={`${searchKbd.className} docs-search-kbd`}>
              ⌘K
            </kbd>
          </button>

          <ToggleThemeButton />

          <div {...mobileMenuWrap}>
            <HeaderMenu />
          </div>
        </div>
      </div>
    </header>
  )
}
