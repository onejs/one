import { type Href, Link, Slot, style } from 'one'
import type { ReactNode } from 'react'
import { ChevronLeft, ChevronRight } from '~/components/icons'
import { TopNav } from '~/components/TopNav'
import { DocsMenuContents } from '~/features/docs/DocsMenuContents'
import { useDocsMenu } from '~/features/docs/useDocsMenu'
import { ContainerDocs } from '~/features/site/Containers'
import { ScrollView } from '~/features/site/ScrollView'
import { row } from '~/features/site/styles'

const sidebarShell = style({
  overflow: 'hidden',
  marginInline: 'auto',
  display: 'flex',
  flexDirection: { default: 'column', gtMd: 'row' },
  maxWidth: 1320,
  zIndex: 100,
})

const fixedSidebar = style({
  position: 'fixed',
  top: 56,
  overflow: 'hidden',
  width: { default: '100%', gtMd: 240 },
  backgroundColor: 'transparent',
  bottom: { gtMd: 0 },
  zIndex: 50,
  display: { default: 'none', gtMd: 'flex' },
  flexDirection: 'column',
  borderRightWidth: 1,
  borderRightStyle: 'solid',
  borderRightColor: 'var(--borderColor)',
})

const sidebarBody = style({
  paddingTop: 38,
  paddingRight: 10,
  paddingBottom: 60,
})

const pagerRow = style(row, {
  marginTop: 72,
  marginBottom: 40,
  gap: 14,
  justifyContent: 'space-between',
})

const pagerCard = style(row, {
  flex: 1,
  width: '50%',
  paddingBlock: { default: 18, sm: 14 },
  paddingInline: { default: 20, sm: 14 },
  borderRadius: 12,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: { default: 'var(--borderColor)', hover: 'var(--color5)' },
  backgroundColor: { default: 'transparent', hover: 'var(--color2)', active: 'var(--color3)' },
  gap: { default: 14, sm: 10 },
  transition: 'border-color 140ms ease, background-color 140ms ease',
  alignItems: 'center',
  textDecoration: 'none',
})

const pagerCardNext = style(pagerCard, {
  justifyContent: 'flex-end',
})

const pagerLabel = style({
  display: 'block',
  userSelect: 'none',
  fontSize: 12,
  lineHeight: '16px',
  fontWeight: 500,
  color: 'var(--color10)',
  marginBottom: 2,
})

const pagerTitle = style({
  display: 'block',
  userSelect: 'none',
  fontSize: 15,
  lineHeight: '22px',
  fontWeight: 600,
  color: 'var(--color12)',
})

// useDocsMenu picks the documentation sidebar and pager from the path.
export function DocsLayout({ showNavigation = true }: { showNavigation?: boolean }) {
  const { next, previous } = useDocsMenu()

  return (
    <>
      <TopNav />

      {showNavigation && (
        <div {...sidebarShell}>
          <aside {...fixedSidebar} aria-label="Documentation navigation">
            <ScrollView style={{ flex: 1 }}>
              <div {...sidebarBody}>
                <DocsMenuContents />
                <div style={{ height: 120 }} />
              </div>
            </ScrollView>
          </aside>
        </div>
      )}

      <ContainerDocs style={showNavigation ? undefined : { marginInline: 'auto' }}>
        <main>
          <Slot />
        </main>

        {showNavigation && (previous || next) && (
          <nav {...pagerRow} aria-label="Pagination navigation">
            {previous && (
              <Link
                href={previous.route as Href}
                className={`${pagerCard.className} text-underline-none docs-pager-card`}
              >
                <span className="docs-pager-arrow">
                  <ChevronLeft color="var(--color10)" />
                </span>

                <span className="docs-pager-text-prev">
                  <span {...pagerLabel}>Previous</span>
                  <span {...pagerTitle}>{previous.title}</span>
                </span>
              </Link>
            )}

            {next && (
              <Link
                href={next.route as Href}
                className={`${pagerCardNext.className} text-underline-none docs-pager-card`}
              >
                <span className="docs-pager-text-next" style={{ textAlign: 'right' }}>
                  <span {...pagerLabel}>Next</span>
                  <span {...pagerTitle}>{next.title}</span>
                </span>

                <span className="docs-pager-arrow">
                  <ChevronRight color="var(--color10)" />
                </span>
              </Link>
            )}
          </nav>
        )}
      </ContainerDocs>
    </>
  )
}

export type NavItemProps = {
  children: ReactNode
  active?: boolean
  href: string
  pending?: boolean
  external?: boolean
}
