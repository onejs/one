'use client'

import { useEffect, useState } from 'react'
import { DemoShell, solidBtn } from './DemoShell'

const STREAM_CHUNKS = [
  { kind: 'heading' as const, text: 'Morning in Higashiyama' },
  {
    kind: 'paragraph' as const,
    text: 'Start at 7:00 AM before the tour buses reach Kiyomizu-dera. Walk down Ninenzaka for espresso and cedar-shaded alleys.',
  },
  {
    kind: 'stop' as const,
    title: 'Kiyomizu-dera Terrace',
    time: '07:15',
    note: 'Clear morning light over the wooden stage and maple valley.',
  },
  {
    kind: 'table' as const,
    rows: [
      ['07:15', 'Kiyomizu-dera', '45 min'],
      ['08:20', 'Ninenzaka Coffee', '30 min'],
      ['09:10', 'Yasaka Pagoda', '25 min'],
    ],
  },
  {
    kind: 'paragraph' as const,
    text: 'Each block above is parsed incrementally and renders interactive components inline without re-parsing prior turns.',
  },
]

export function FieldNotesDemo() {
  const [step, setStep] = useState(STREAM_CHUNKS.length)
  const [streaming, setStreaming] = useState(false)

  useEffect(() => {
    if (!streaming) return
    if (step >= STREAM_CHUNKS.length) {
      setStreaming(false)
      return
    }
    const id = window.setTimeout(() => setStep((s) => s + 1), 360)
    return () => window.clearTimeout(id)
  }, [streaming, step])

  const replay = () => {
    setStep(1)
    setStreaming(true)
  }

  return (
    <DemoShell
      title="Field Notes: streaming Markdown with component blocks"
      note="Modeled on examples/one-v3-markdown"
      actions={
        <button type="button" {...solidBtn} onClick={replay}>
          {streaming ? 'Streaming...' : 'Replay stream'}
        </button>
      }
    >
      <div
        style={{
          display: 'flex',
          flexDirection: 'column',
          gap: 12,
          padding: 16,
          borderRadius: 12,
          border: '1px solid var(--borderColor)',
          background: 'var(--color1)',
          minHeight: 220,
        }}
      >
        {STREAM_CHUNKS.slice(0, step).map((chunk, i) => {
          if (chunk.kind === 'heading') {
            return (
              <p
                key={i}
                style={{
                  margin: 0,
                  fontSize: 17,
                  fontWeight: 600,
                  color: 'var(--color12)',
                }}
              >
                {chunk.text}
              </p>
            )
          }
          if (chunk.kind === 'paragraph') {
            return (
              <p
                key={i}
                style={{
                  margin: 0,
                  fontSize: 14.5,
                  lineHeight: '22px',
                  color: 'var(--color11)',
                }}
              >
                {chunk.text}
              </p>
            )
          }
          if (chunk.kind === 'stop') {
            return (
              <div
                key={i}
                style={{
                  display: 'flex',
                  alignItems: 'center',
                  justifyContent: 'space-between',
                  gap: 12,
                  padding: '12px 14px',
                  borderRadius: 10,
                  background: 'var(--color2)',
                  border: '1px solid var(--borderColor)',
                }}
              >
                <div style={{ display: 'flex', flexDirection: 'column', gap: 2 }}>
                  <span style={{ fontSize: 14, fontWeight: 600, color: 'var(--color12)' }}>
                    {chunk.title}
                  </span>
                  <span style={{ fontSize: 13, color: 'var(--color10)' }}>{chunk.note}</span>
                </div>
                <span
                  style={{
                    fontVariantNumeric: 'tabular-nums',
                    fontSize: 12.5,
                    color: 'var(--color10)',
                  }}
                >
                  {chunk.time}
                </span>
              </div>
            )
          }
          return (
            <table key={i} style={{ width: '100%', borderCollapse: 'collapse', fontSize: 13.5 }}>
              <thead>
                <tr
                  style={{
                    borderBottom: '1px solid var(--borderColor)',
                    color: 'var(--color10)',
                    textAlign: 'left',
                  }}
                >
                  <th style={{ padding: '6px 0', fontWeight: 600 }}>Time</th>
                  <th style={{ padding: '6px 0', fontWeight: 600 }}>Stop</th>
                  <th style={{ padding: '6px 0', fontWeight: 600, textAlign: 'right' }}>
                    Duration
                  </th>
                </tr>
              </thead>
              <tbody>
                {chunk.rows.map((r) => (
                  <tr key={r[0]} style={{ borderBottom: '1px solid var(--borderColor)' }}>
                    <td
                      style={{
                        padding: '6px 0',
                        fontFamily: 'var(--font-mono)',
                        color: 'var(--color10)',
                      }}
                    >
                      {r[0]}
                    </td>
                    <td style={{ padding: '6px 0', color: 'var(--color12)' }}>{r[1]}</td>
                    <td style={{ padding: '6px 0', textAlign: 'right', color: 'var(--color10)' }}>
                      {r[2]}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          )
        })}
      </div>
    </DemoShell>
  )
}
