import { type Href, Link, style } from 'one'
import { col, row } from '~/features/site/styles'

export type OverviewCardItem = {
  id: string
  title: string
  description: string
  href: string
  links: { label: string; href: string }[]
}

const grid = style({
  display: 'grid',
  gridTemplateColumns: { default: 'repeat(2, minmax(0, 1fr))', sm: '1fr' },
  gap: 14,
  marginTop: 22,
  marginBottom: 32,
})

const card = style(col, {
  padding: 20,
  borderRadius: 14,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: { default: 'var(--borderColor)', hover: 'var(--color5)' },
  backgroundColor: 'var(--color2)',
  gap: 10,
  transition: 'border-color 140ms ease',
})

const cardHeader = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 8,
})

const cardTitle = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 16.5,
  lineHeight: '22px',
  fontWeight: 600,
  letterSpacing: -0.2,
  color: 'var(--color12)',
  textDecoration: 'none',
})

const cardDesc = style({
  fontSize: 13.5,
  lineHeight: '20px',
  color: 'var(--color10)',
  margin: 0,
})

const chipRow = style(row, {
  flexWrap: 'wrap',
  gap: 6,
  marginTop: 4,
})

const chip = style({
  display: 'inline-flex',
  alignItems: 'center',
  fontSize: 12.5,
  lineHeight: '17px',
  fontWeight: 500,
  paddingInline: 9,
  paddingBlock: 4,
  borderRadius: 8,
  color: { default: 'var(--color11)', hover: 'var(--color12)' },
  backgroundColor: { default: 'var(--color1)', hover: 'var(--color3)' },
  borderWidth: 0,
  textDecoration: 'none',
  transition: 'background-color 120ms ease, color 120ms ease',
})

const sampleBox = style({
  marginTop: 4,
  marginBottom: 8,
  padding: 16,
  borderRadius: 10,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  backgroundColor: 'var(--color2)',
  overflowX: 'auto',
})

const samplePre = style({
  margin: 0,
  fontFamily: 'var(--font-mono)',
  fontSize: 13,
  lineHeight: '21px',
  color: 'var(--color12)',
})

export function SectionOverviewSnippet({ code }: { code: string }) {
  return (
    <div {...sampleBox}>
      <pre {...samplePre}>
        <code>{code}</code>
      </pre>
    </div>
  )
}

export function SectionOverviewGrid({ items }: { items: OverviewCardItem[] }) {
  return (
    <div {...grid}>
      {items.map((item) => (
        <section key={item.id} id={item.id} {...card} style={{ scrollMarginTop: 96 }}>
          <div {...cardHeader}>
            <Link href={item.href as Href} {...cardTitle} className={`${cardTitle.className} text-underline-none`}>
              {item.title}
            </Link>
          </div>
          <p {...cardDesc}>{item.description}</p>
          <div {...chipRow}>
            {item.links.map((link) => (
              <Link
                key={link.href}
                href={link.href as Href}
                className={`${chip.className} text-underline-none`}
              >
                {link.label}
              </Link>
            ))}
          </div>
        </section>
      ))}
    </div>
  )
}
