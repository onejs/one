import type { ReactNode } from 'react'
import { CopyCodeButton } from './CopyCodeButton'

export function DocsCodeBlock({
  children,
  code,
  language,
  fileName,
}: {
  children: ReactNode
  code: string
  language?: string
  fileName?: string
}) {
  const isTerminal =
    !fileName &&
    (language === 'bash' || language === 'sh' || language === 'shell' || language === 'zsh')

  return (
    <figure className="docs-code-frame">
      {(fileName || isTerminal) && (
        <div className="docs-code-header">
          {isTerminal ? (
            <span className="docs-code-dots" aria-hidden="true">
              <span className="docs-code-dot" />
              <span className="docs-code-dot" />
              <span className="docs-code-dot" />
            </span>
          ) : (
            <span>{fileName}</span>
          )}
        </div>
      )}
      <CopyCodeButton code={code} />
      <pre className="docs-code-pre">
        <code className={language ? `language-${language}` : undefined}>{children}</code>
      </pre>
    </figure>
  )
}
