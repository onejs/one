'use client'

import { style } from 'one'
import { useState } from 'react'
import { col, row } from '~/features/site/styles'

export const FRAMEWORKS = ['One', 'One v2', 'TanStack', 'Exact', 'RN', 'UIKit'] as const
export type Framework = (typeof FRAMEWORKS)[number]

export type BenchmarkCategory = 'web' | 'ios' | 'agents'

export type BenchmarkResult = { value: number; label: string; failed?: boolean }

export type BenchmarkComparison = {
  title: string
  category: BenchmarkCategory
  results: Partial<Record<Framework, BenchmarkResult>>
  unsupported: Framework[]
}

const WEB_ONLY: Framework[] = ['RN', 'UIKit']

export const HEADLINE_STATS = [
  { value: '7', unit: 'ms', label: 'to first byte' },
  { value: '113', unit: 'ms', label: 'to content on screen' },
  { value: '60', unit: 'ms', label: 'from saving a file to seeing it' },
  { value: '3.3', unit: 's', label: 'to start the dev server cold' },
  { value: '18', unit: 's', label: 'for a production build' },
  { value: '235', unit: 'KB', label: 'of JavaScript per route' },
  { value: '39', unit: 'KB', label: 'of CSS per route' },
  { value: '78', unit: 'MiB', label: 'of production server memory' },
]

export const AGENT_STATS = [
  { value: '2x', label: 'faster than Exact for an agent to build the Pokédex app' },
  { value: '32%', label: 'fewer tokens than Exact on the same app' },
  { value: '53/54', label: 'acceptance tests passed on the first unattended run' },
]

export const COMPARISONS: BenchmarkComparison[] = [
  {
    title: 'Content on screen',
    category: 'web',
    results: {
      'One': { value: 113.27, label: '113 ms' },
      'One v2': { value: 197.54, label: '198 ms' },
      TanStack: { value: 150.62, label: '151 ms' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'First byte',
    category: 'web',
    results: {
      'One': { value: 7.35, label: '7.4 ms' },
      'One v2': { value: 14.5, label: '14.5 ms' },
      TanStack: { value: 14.95, label: '15.0 ms' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'Production build',
    category: 'web',
    results: {
      'One': { value: 18.33, label: '18.3 s' },
      'One v2': { value: 47.59, label: '47.6 s' },
      TanStack: { value: 34.36, label: '34.4 s' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'Dev server ready',
    category: 'web',
    results: {
      'One': { value: 3.32, label: '3.3 s' },
      'One v2': { value: 13.73, label: '13.7 s' },
      TanStack: { value: 10.58, label: '10.6 s' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'Cold start to content',
    category: 'web',
    results: {
      'One': { value: 6.44, label: '6.4 s' },
      'One v2': { value: 14.6, label: '14.6 s' },
      TanStack: { value: 10.98, label: '11.0 s' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'Edit to screen',
    category: 'web',
    results: {
      'One': { value: 60.2, label: '60 ms' },
      TanStack: { value: 342.9, label: '343 ms' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'JavaScript per route',
    category: 'web',
    results: {
      'One': { value: 234.8, label: '235 KB' },
      'One v2': { value: 295.3, label: '295 KB' },
      TanStack: { value: 265.5, label: '266 KB' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'CSS per route',
    category: 'web',
    results: {
      'One': { value: 39.3, label: '39 KB' },
      'One v2': { value: 87.3, label: '87 KB' },
      TanStack: { value: 46.4, label: '46 KB' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'Server memory',
    category: 'web',
    results: {
      'One': { value: 78.2, label: '78 MiB' },
      'One v2': { value: 119.4, label: '119 MiB' },
      TanStack: { value: 93.3, label: '93 MiB' },
    },
    unsupported: WEB_ONLY,
  },
  {
    title: 'iOS content ready',
    category: 'ios',
    results: {
      'One': { value: 4157, label: '4.16 s' },
      Exact: { value: 4261, label: '4.26 s' },
      RN: { value: 4164, label: '4.16 s' },
      UIKit: { value: 4102, label: '4.10 s' },
    },
    unsupported: ['TanStack'],
  },
  {
    title: 'Agent tokens, web app',
    category: 'agents',
    results: {
      'One': { value: 5.53, label: '5.5M' },
      TanStack: { value: 8.0, label: 'failed', failed: true },
      Exact: { value: 8.12, label: '8.1M' },
    },
    unsupported: [],
  },
  {
    title: 'Agent time, web and iOS',
    category: 'agents',
    results: {
      'One': { value: 38.5, label: '39 min' },
      Exact: { value: 101.4, label: '101 min' },
    },
    unsupported: ['TanStack', 'UIKit'],
  },
]

const cardCell = style(col, {
  padding: { default: 22, sm: 16 },
  gap: 12,
})

const cardTitle = style({
  fontFamily: 'var(--font-heading)',
  fontWeight: 600,
  fontSize: 16,
  lineHeight: '22px',
  letterSpacing: -0.2,
  color: 'var(--color12)',
})

export function ComparisonCard({ chart }: { chart: BenchmarkComparison }) {
  const max = Math.max(...Object.values(chart.results).map((result) => result.value))
  return (
    <div {...cardCell}>
      <span {...cardTitle}>{chart.title}</span>
      <div className="bench">
        {FRAMEWORKS.map((name) => {
          const result = chart.results[name]
          const lead = name === 'One'
          if (!result) {
            const reason = chart.unsupported.includes(name) ? 'Not supported' : 'Not measured'
            return (
              <div key={name} className="bench-row bench-row-empty" title={reason}>
                <span style={{ fontSize: 13, color: 'var(--color12)' }}>{name}</span>
                <span className="bench-empty" role="img" aria-label={reason} />
                <span />
              </div>
            )
          }
          return (
            <div key={name} className="bench-row">
              <span
                style={{
                  fontSize: 13,
                  fontWeight: lead ? 600 : 400,
                  color: 'var(--color12)',
                }}
              >
                {name}
              </span>
              <div
                className={lead ? 'home-bar home-bar-lead' : 'home-bar'}
                style={{ width: `${Math.max((result.value / max) * 100, 3)}%` }}
              />
              <span
                style={{
                  fontFamily: 'var(--font-mono)',
                  fontSize: 13,
                  fontWeight: lead ? 600 : 400,
                  color: result.failed ? 'var(--color10)' : 'var(--color12)',
                  textAlign: 'right',
                }}
              >
                {result.label}
              </span>
            </div>
          )
        })}
      </div>
    </div>
  )
}

const wrap = style(col, {
  gap: 16,
  marginBlock: 24,
})

const barHeader = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 12,
  flexWrap: 'wrap',
})

const filterBar = style(row, {
  alignItems: 'center',
  gap: 4,
  padding: 3,
  borderRadius: 999,
  backgroundColor: 'var(--color3)',
})

const filterNote = style({
  fontSize: 13,
  lineHeight: '18px',
  color: 'var(--color10)',
})

const FILTER_OPTIONS: { id: 'all' | BenchmarkCategory; label: string }[] = [
  { id: 'all', label: 'All (12)' },
  { id: 'web', label: 'Web' },
  { id: 'ios', label: 'Native iOS' },
  { id: 'agents', label: 'Coding agents' },
]

export function BenchmarkCharts({
  category: initialCategory = 'all',
  columns = 2,
}: {
  category?: 'all' | BenchmarkCategory
  columns?: number
}) {
  const [filter, setFilter] = useState<'all' | BenchmarkCategory>(initialCategory)
  const items =
    filter === 'all' ? COMPARISONS : COMPARISONS.filter((c) => c.category === filter)

  return (
    <div {...wrap}>
      <div {...barHeader}>
        <div {...filterBar} role="tablist" aria-label="Benchmark category">
          {FILTER_OPTIONS.map((opt) => {
            const active = filter === opt.id
            return (
              <button
                key={opt.id}
                type="button"
                role="tab"
                aria-selected={active}
                onClick={() => setFilter(opt.id)}
                style={{
                  border: 0,
                  borderRadius: 999,
                  padding: '5px 12px',
                  fontSize: 13,
                  lineHeight: '18px',
                  fontWeight: active ? 600 : 500,
                  cursor: 'pointer',
                  backgroundColor: active ? 'var(--color1)' : 'transparent',
                  color: active ? 'var(--color12)' : 'var(--color11)',
                  boxShadow: active ? '0 1px 3px rgba(0,0,0,0.08)' : 'none',
                  transition: 'background-color 120ms ease, color 120ms ease',
                }}
              >
                {opt.label}
              </button>
            )
          })}
        </div>
        <span {...filterNote}>Shorter bars are better.</span>
      </div>

      <div
        className="home-grid"
        style={
          {
            '--columns': Math.min(columns, items.length || 1),
            '--mobile-columns': 1,
          } as React.CSSProperties
        }
      >
        {items.map((chart) => (
          <ComparisonCard key={chart.title} chart={chart} />
        ))}
      </div>
    </div>
  )
}
