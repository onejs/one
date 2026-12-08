'use client'

import { style } from 'one'
import { useState } from 'react'

const copyBtn = style({
  display: 'inline-flex',
  alignItems: 'center',
  gap: 6,
  paddingInline: 11,
  paddingBlock: 5,
  fontSize: 12.5,
  lineHeight: '16px',
  fontWeight: 500,
  color: { default: 'var(--color11)', hover: 'var(--color12)' },
  backgroundColor: { default: 'var(--color2)', hover: 'var(--color3)' },
  borderWidth: 0,
  borderRadius: 999,
  cursor: 'pointer',
  flexShrink: 0,
  transition: 'background-color 140ms ease, color 140ms ease',
})

export function CopyPageButton({ markdown }: { markdown: string }) {
  const [copied, setCopied] = useState(false)

  return (
    <button
      type="button"
      className={`${copyBtn.className} docs-copy-page`}
      aria-label="Copy page as Markdown"
      onClick={() => {
        navigator.clipboard?.writeText(markdown).catch(() => {})
        setCopied(true)
        setTimeout(() => setCopied(false), 1800)
      }}
    >
      <svg
        width="13"
        height="13"
        viewBox="0 0 24 24"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
        aria-hidden="true"
      >
        {copied ? (
          <polyline points="20 6 9 17 4 12" />
        ) : (
          <>
            <rect width="14" height="14" x="8" y="8" rx="2" ry="2" />
            <path d="M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2" />
          </>
        )}
      </svg>
      <span>{copied ? 'Copied' : 'Copy page'}</span>
    </button>
  )
}
