'use client'

import { Link, style } from 'one'
import { Popover, Sheet } from 'one/ui'
import * as React from 'react'
import { Menu } from '~/components/icons'
import { useDocsMenu } from '~/features/docs/useDocsMenu'
import { OneMark } from '../brand/Logo'
import { DocsMenuContents } from '../docs/DocsMenuContents'
import { DocsSectionTabs } from '../docs/DocsSectionTabs'
import { SocialLinksRow } from './SocialLinksRow'
import { col, row } from './styles'

const triggerBtn = style({
  position: 'relative',
  display: 'inline-flex',
  alignItems: 'center',
  justifyContent: 'center',
  width: 34,
  height: 34,
  padding: 0,
  borderRadius: 999,
  borderWidth: 0,
  backgroundColor: {
    default: 'transparent',
    hover: 'rgba(0, 0, 0, 0.06)',
    active: 'rgba(0, 0, 0, 0.1)',
  },
  cursor: 'pointer',
  transition: 'background-color 140ms ease',
})

const triggerBtnActive = style(triggerBtn, {
  backgroundColor: 'var(--color3)',
})

const popoverSurface = style({
  backgroundColor: 'var(--bodyBg)',
  maxWidth: 360,
  minWidth: 280,
  borderRadius: 16,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  boxShadow: '0 20px 44px rgba(0, 0, 0, 0.16)',
  overflow: 'visible',
})

const popoverScroll = style({
  maxHeight: '80vh',
  overflowY: 'auto',
  borderRadius: 15,
})

const menuBody = style(col, {
  width: '100%',
  padding: 18,
  gap: 14,
  alignItems: 'flex-start',
  flexShrink: 0,
})

const sheetBackdrop = style({
  backgroundColor: 'rgba(0, 0, 0, 0.36)',
})

const sheetPopup = style(col, {
  width: '100%',
  minHeight: '100%',
  backgroundColor: 'var(--bodyBg)',
  borderTopLeftRadius: 20,
  borderTopRightRadius: 20,
  paddingBottom: 'max(24px, env(safe-area-inset-bottom) + 16px)',
  boxShadow: '0 -12px 36px rgba(0, 0, 0, 0.18)',
  outline: 'none',
})

const sheetHeader = style(row, {
  marginTop: 14,
  paddingInline: 18,
  alignItems: 'center',
  flexShrink: 0,
})

function useIsCompactViewport() {
  const [compact, setCompact] = React.useState(false)
  React.useEffect(() => {
    const mq = window.matchMedia('(max-width: 800px)')
    setCompact(mq.matches)
    const onChange = (e: MediaQueryListEvent) => setCompact(e.matches)
    mq.addEventListener('change', onChange)
    return () => mq.removeEventListener('change', onChange)
  }, [])
  return compact
}

export const HeaderMenu = React.memo(function HeaderMenu() {
  const { open, setOpen } = useDocsMenu()
  const isCompact = useIsCompactViewport()
  const triggerStyle = open ? triggerBtnActive : triggerBtn

  if (isCompact) {
    return (
      <Sheet.Root
        open={open}
        onOpenChange={(next) => setOpen(next)}
        initialFocus="popup"
      >
        <Sheet.Trigger
          className={`${triggerStyle.className} theme-toggle-btn`}
          aria-label="Open navigation menu"
        >
          <Menu color="var(--color12)" size={18} strokeWidth={2} />
        </Sheet.Trigger>

        <Sheet.Viewport className="one-sheet-viewport">
          <Sheet.Backdrop {...sheetBackdrop} />
          <Sheet.Popup {...sheetPopup}>
            <div {...sheetHeader}>
              <Link href="/" aria-label="One home" className="text-underline-none">
                <OneMark size={28} />
              </Link>
              <div style={{ flex: 1 }} />
              <SocialLinksRow />
            </div>
            <div {...menuBody} aria-label="Navigation menu">
              {open ? (
                <>
                  <DocsSectionTabs />
                  <DocsMenuContents inMenu />
                </>
              ) : null}
            </div>
          </Sheet.Popup>
        </Sheet.Viewport>
      </Sheet.Root>
    )
  }

  return (
    <Popover.Root open={open} onOpenChange={(next) => setOpen(next)}>
      <Popover.Trigger
        className={`${triggerStyle.className} theme-toggle-btn`}
        aria-label="Open navigation menu"
      >
        <Menu color="var(--color12)" size={18} strokeWidth={2} />
      </Popover.Trigger>

      <Popover.Popup
        side="bottom"
        align="end"
        sideOffset={10}
        collisionPadding={20}
        className={`${popoverSurface.className} one-popup`}
      >
        <Popover.Arrow className="one-popover-arrow" />
        <div {...popoverScroll}>
          <div {...menuBody} aria-label="Navigation menu">
            <DocsSectionTabs />
            <DocsMenuContents inMenu />
          </div>
        </div>
      </Popover.Popup>
    </Popover.Root>
  )
})
