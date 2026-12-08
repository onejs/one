'use client'

import { style } from 'one'
import type { ReactNode } from 'react'
import { col, row } from '~/features/site/styles'

export const demoFrame = style(col, {
  marginBlock: 22,
  borderRadius: 16,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  backgroundColor: 'var(--color2)',
  overflow: 'hidden',
})

const demoHeader = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 12,
  paddingInline: 18,
  paddingBlock: 11,
  borderBottomWidth: 1,
  borderBottomStyle: 'solid',
  borderBottomColor: 'var(--borderColor)',
  backgroundColor: 'var(--color1)',
  flexWrap: 'wrap',
})

const demoTitle = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 14,
  lineHeight: '20px',
  fontWeight: 600,
  color: 'var(--color12)',
})

const demoMeta = style({
  fontSize: 12.5,
  lineHeight: '18px',
  color: 'var(--color10)',
})

const demoBody = style(col, {
  padding: { default: 20, sm: 16 },
  gap: 16,
})

export const pillBtn = style({
  display: 'inline-flex',
  alignItems: 'center',
  justifyContent: 'center',
  gap: 6,
  height: 34,
  paddingInline: 14,
  borderRadius: 999,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  backgroundColor: { default: 'var(--color1)', hover: 'var(--color3)' },
  color: 'var(--color12)',
  fontSize: 13.5,
  fontWeight: 500,
  cursor: 'pointer',
  transition: 'background-color 120ms ease, border-color 120ms ease',
})

export const solidBtn = style({
  display: 'inline-flex',
  alignItems: 'center',
  justifyContent: 'center',
  gap: 6,
  height: 34,
  paddingInline: 14,
  borderRadius: 999,
  borderWidth: 0,
  backgroundColor: { default: 'var(--color12)', hover: 'var(--color11)' },
  color: 'var(--color1)',
  fontSize: 13.5,
  fontWeight: 600,
  cursor: 'pointer',
  transition: 'opacity 120ms ease',
})

export const fieldInput = style({
  height: 36,
  paddingInline: 12,
  borderRadius: 10,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--borderColor)',
  backgroundColor: 'var(--color1)',
  color: 'var(--color12)',
  fontSize: 14,
  fontFamily: 'var(--font-body)',
  width: '100%',
  boxSizing: 'border-box',
})

export function DemoShell({
  title,
  note,
  actions,
  children,
}: {
  title: string
  note?: string
  actions?: ReactNode
  children: ReactNode
}) {
  return (
    <div {...demoFrame}>
      <div {...demoHeader}>
        <div
          style={{
            display: 'flex',
            flexDirection: 'column',
            gap: 1,
            minWidth: 0,
            flex: '1 1 200px',
          }}
        >
          <span {...demoTitle}>{title}</span>
          {note ? <span {...demoMeta}>{note}</span> : null}
        </div>
        {actions ? (
          <div style={{ display: 'flex', alignItems: 'center', gap: 8, flexShrink: 0 }}>
            {actions}
          </div>
        ) : null}
      </div>
      <div {...demoBody}>{children}</div>
    </div>
  )
}
