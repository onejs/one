'use client'

import { useState } from 'react'

export function CopyCodeButton({ code }: { code: string }) {
  const [copied, setCopied] = useState(false)

  return (
    <button
      type="button"
      className="docs-code-copy"
      data-copied={copied ? 'true' : undefined}
      aria-label="Copy code"
      onClick={() => {
        navigator.clipboard?.writeText(code).catch(() => {})
        setCopied(true)
        setTimeout(() => setCopied(false), 1800)
      }}
    >
      {copied ? 'Copied' : 'Copy'}
    </button>
  )
}
