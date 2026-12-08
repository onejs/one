import { style } from 'one'
import { SocialLinksRow } from '~/features/site/SocialLinksRow'
import { OneMark } from '../brand/Logo'
import { Link } from './Link'
import { row } from './styles'

const footerRow = style(row, {
  paddingBlock: 44,
  marginTop: 24,
  flexDirection: { default: 'row', sm: 'column' },
  justifyContent: { default: 'space-between', sm: 'center' },
  alignItems: 'center',
  gap: 20,
})

const leftRow = style(row, {
  alignItems: 'center',
  gap: 20,
  flexDirection: { default: 'row', sm: 'column' },
  justifyContent: { sm: 'center' },
})

const footerLink = style({
  fontSize: 14,
  lineHeight: '20px',
  color: { default: 'var(--color10)', hover: 'var(--color12)' },
  cursor: 'pointer',
  transition: 'color 120ms ease',
})

const socialRow = style(row, {
  alignItems: 'center',
})

const copyright = style({
  margin: 0,
  color: 'var(--color10)',
  fontSize: 13.5,
  lineHeight: '20px',
})

export const Footer = () => {
  return (
    <footer {...footerRow}>
      <div {...leftRow}>
        <Link href="/" aria-label="One home" className="text-underline-none">
          <div style={{ cursor: 'pointer', display: 'flex', alignItems: 'center' }}>
            <OneMark size={28} />
          </div>
        </Link>

        <div {...socialRow}>
          <SocialLinksRow showDiscord />
        </div>

        <Link href="/docs/introduction" className="text-underline-none">
          <span {...footerLink}>Docs</span>
        </Link>
      </div>

      <p {...copyright}>Copyright 2026 Tamagui, LLC</p>
    </footer>
  )
}
