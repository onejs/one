import { style } from 'one'
import { ScrollView } from '../site/ScrollView'
import { col } from '../site/styles'

export type DocHeading = {
  id: string
  title: string
  priority: number
}

const asideStyle = style(col, {
  display: { default: 'none', gtMd: 'flex' },
  pointerEvents: { gtMd: 'none' },
  flexShrink: { gtMd: 0 },
  zIndex: { gtMd: 1 },
  position: { gtMd: 'fixed' },
  top: { gtMd: 102 },
  bottom: { gtMd: 0 },
  width: { gtMd: 210, gtLg: 'min(215px, calc(50vw - 440px))' },
  right: { gtMd: 0, gtLg: 'auto' },
  left: { gtLg: '50%' },
  marginLeft: { gtLg: 420 },
  paddingRight: { gtMd: 20, gtLg: 0 },
})

const navStyle = style(col, {
  gap: 8,
  flex: 1,
  overflow: 'hidden',
  pointerEvents: 'auto',
})

const quickNavHeading = style({
  margin: 0,
  paddingLeft: 12,
  userSelect: 'none',
  fontSize: 12,
  lineHeight: '18px',
  fontWeight: 600,
  color: 'var(--color11)',
})

const railList = style({
  margin: 0,
  padding: 0,
  paddingLeft: 12,
  borderLeftWidth: 1,
  borderLeftStyle: 'solid',
  borderLeftColor: 'var(--borderColor)',
  listStyleType: 'none',
})

const listItem = style({
  listStyleType: 'none',
  margin: 0,
  paddingBlock: 3,
})

const listItemSub = style(listItem, {
  paddingLeft: 10,
})

const quickNavLink = style({
  display: 'block',
  fontSize: 12.5,
  lineHeight: '18px',
  color: { default: 'var(--color10)', hover: 'var(--color12)' },
  textDecoration: 'none',
  cursor: 'pointer',
  transition: 'color 120ms ease',
})

export function DocsRightSidebar({ headings = [] }: { headings?: DocHeading[] }) {
  return (
    <aside {...asideStyle}>
      <nav
        {...navStyle}
        aria-labelledby="site-quick-nav-heading"
        style={{ display: headings.length === 0 ? 'none' : 'flex' }}
      >
        <h2 {...quickNavHeading} id="site-quick-nav-heading">
          On this page
        </h2>

        <div style={{ flex: 1, overflow: 'hidden', display: 'flex', flexDirection: 'column' }}>
          <ScrollView style={{ flex: 1 }}>
            <div style={{ paddingBottom: 60 }}>
              <ul {...railList}>
                {headings.map(({ id, title, priority }, i) => (
                  <li key={`${id}-${i}`} {...(priority > 2 ? listItemSub : listItem)}>
                    <a
                      href={`#${id}`}
                      className={`${quickNavLink.className} text-underline-none`}
                    >
                      {title}
                    </a>
                  </li>
                ))}
              </ul>
            </div>
          </ScrollView>
        </div>
      </nav>
    </aside>
  )
}
