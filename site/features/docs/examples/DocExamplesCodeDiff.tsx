'use client'

import { Code, Diff } from 'one/ui'
import { useState } from 'react'
import { DemoShell, pillBtn } from './DemoShell'

const SAMPLE_BEFORE = `export function Badge({ count }: { count: number }) {
  if (count === 0) return null
  return (
    <span className="badge">
      {count}
    </span>
  )
}`

const SAMPLE_AFTER = `export function Badge({ count }: { count: number }) {
  if (count <= 0) return null
  const label = count > 99 ? '99+' : String(count)
  return (
    <span className="badge" aria-label={\`\${label} unread\`}>
      {label}
    </span>
  )
}`

export function CodeDiffDemo() {
  const [mode, setMode] = useState<'diff' | 'code'>('diff')
  const [layout, setLayout] = useState<'split' | 'stacked'>('stacked')
  const [lineNumbers, setLineNumbers] = useState(true)

  return (
    <DemoShell
      title="Live Code and Diff"
      note="Interactive One.UI.Code and One.UI.Diff"
      actions={
        <>
          <div
            style={{
              display: 'inline-flex',
              gap: 2,
              padding: 2,
              borderRadius: 999,
              background: 'var(--color3)',
            }}
          >
            {(['diff', 'code'] as const).map((m) => (
              <button
                key={m}
                type="button"
                onClick={() => setMode(m)}
                style={{
                  border: 0,
                  borderRadius: 999,
                  padding: '3px 10px',
                  fontSize: 12,
                  fontWeight: mode === m ? 600 : 500,
                  cursor: 'pointer',
                  background: mode === m ? 'var(--color1)' : 'transparent',
                  color: mode === m ? 'var(--color12)' : 'var(--color11)',
                }}
              >
                {m === 'diff' ? 'Diff' : 'Code'}
              </button>
            ))}
          </div>
          {mode === 'diff' && (
            <button
              type="button"
              {...pillBtn}
              onClick={() => setLayout((l) => (l === 'split' ? 'stacked' : 'split'))}
            >
              {layout === 'split' ? 'Split' : 'Stacked'}
            </button>
          )}
          <button type="button" {...pillBtn} onClick={() => setLineNumbers((v) => !v)}>
            Lines: {lineNumbers ? 'On' : 'Off'}
          </button>
        </>
      }
    >
      {mode === 'code' ? (
        <Code
          code={SAMPLE_AFTER}
          fileName="components/Badge.tsx"
          theme="auto"
          showLineNumbers={lineNumbers}
          highlightLines={[3, 5]}
        />
      ) : (
        <Diff
          oldFile={{ path: 'components/Badge.tsx', content: SAMPLE_BEFORE }}
          newFile={{ path: 'components/Badge.tsx', content: SAMPLE_AFTER }}
          layout={layout}
          theme="auto"
          showLineNumbers={lineNumbers}
          renderAnnotation={(line) =>
            line.type === 'add' && line.newLine === 3 ? (
              <div
                style={{
                  padding: '7px 14px',
                  fontSize: 12.5,
                  color: 'var(--color11)',
                  background: 'var(--color2)',
                  borderTop: '1px solid var(--borderColor)',
                  borderBottom: '1px solid var(--borderColor)',
                }}
              >
                Review note: caps large badge counts cleanly at 99+.
              </div>
            ) : null
          }
        />
      )}
    </DemoShell>
  )
}
