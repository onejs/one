import { type Href, Link, style, usePathname } from 'one'
import { row } from '~/features/site/styles'
import { DOC_SECTIONS, getSectionForPath } from './sections'

const tabList = style(row, {
  alignItems: 'center',
  gap: 22,
  flexWrap: 'wrap',
  maxWidth: '100%',
})

const tabBase = style({
  fontSize: 14,
  lineHeight: '20px',
  letterSpacing: -0.1,
  textDecoration: 'none',
  transition: 'color 140ms ease',
})

const tabActive = style(tabBase, {
  color: 'var(--color12)',
  fontWeight: 600,
})

const tabInactive = style(tabBase, {
  color: { default: 'var(--color10)', hover: 'var(--color12)' },
  fontWeight: 500,
})

function Tab({ href, label, active }: { href: string; label: string; active: boolean }) {
  return (
    <Link
      href={href as Href}
      className={`${(active ? tabActive : tabInactive).className} text-underline-none`}
      role="tab"
      aria-selected={active}
    >
      {label}
    </Link>
  )
}

export const DocsSectionTabs = () => {
  const pathname = usePathname()
  const isBlog = pathname.startsWith('/blog')
  const isExamples = pathname.startsWith('/examples')
  const activeSection = getSectionForPath(pathname)

  return (
    <div {...tabList} role="tablist" aria-label="Site sections">
      {DOC_SECTIONS.map((section) => (
        <Tab
          key={section.id}
          href={section.href}
          label={section.label}
          active={!isBlog && !isExamples && section.id === activeSection.id}
        />
      ))}
      <Tab href="/examples" label="Examples" active={isExamples} />
    </div>
  )
}
