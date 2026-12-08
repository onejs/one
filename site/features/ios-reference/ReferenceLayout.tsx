import './reference.css'
import { Link, Slot, style, usePathname } from 'one'
import { Button, Input } from 'one/ui'
import { useState } from 'react'
import { TopNav } from '~/components/TopNav'
import index from '~/data/ios-reference/index.json'
import { Search } from '~/components/icons'
import { col, row } from '~/features/site/styles'

export const referenceURL = (framework: string, type?: string) =>
  `/ios-reference/${encodeURIComponent(framework)}${type ? `/${encodeURIComponent(type)}` : ''}`
const groups = index.groups
let searchRequest: Promise<[string, string][]> | undefined

const sidebarCol = style(col, {
  gap: 13,
})

const smallText = style({
  margin: 0,
  fontSize: 12,
  lineHeight: '18px',
  color: 'var(--color10)',
})

const headerCol = style(col, {
  gap: 13,
  marginBottom: 39,
})

const summaryText = style({
  margin: 0,
  fontSize: 16,
  lineHeight: '24px',
  color: 'var(--color11)',
  maxWidth: 720,
})

const coverageRow = style(row, {
  gap: 24,
  flexWrap: 'wrap',
  marginBottom: 24,
})

const toggleBtn = style({
  paddingInline: 0,
  paddingBlock: 8,
  borderWidth: 0,
  backgroundColor: 'transparent',
  color: 'var(--color12)',
  cursor: 'pointer',
})

export function ReferenceLayout() {
  const pathname = usePathname()
  const [query, setQuery] = useState('')
  const [names, setNames] = useState<[string, string][]>([])
  const [error, setError] = useState(false)
  const [searching, setSearching] = useState(false)
  const [expanded, setExpanded] = useState(false)
  const loadNames = async () => {
    if (names.length) return
    setSearching(true)
    setError(false)
    try {
      searchRequest ??= fetch('/ios-reference/search.json').then((r) => {
        if (!r.ok) throw new Error('Search unavailable')
        return r
          .json()
          .then((data: Record<string, string[]>) =>
            Object.entries(data).flatMap(([framework, names]) =>
              names.map((name): [string, string] => [framework, name])
            )
          )
      })
      setNames(await searchRequest)
    } catch {
      searchRequest = undefined
      setError(true)
    } finally {
      setSearching(false)
    }
  }
  const matches = query.trim()
    ? names
        .filter(([, name]) => name.toLowerCase().includes(query.trim().toLowerCase()))
        .slice(0, 30)
    : []
  return (
    <>
      <TopNav />
      <div className="ios-reference-shell">
        <aside className="ios-reference-sidebar" aria-label="iOS API reference">
          <div {...sidebarCol}>
            <div className="ios-reference-sidebar-links">
              <Link href="/ios-reference">All frameworks</Link>
              <Link href="/docs/guides-ios-apis">Calling iOS APIs ↗</Link>
            </div>
            <label className="ios-reference-search">
              <Search width={14} height={14} strokeWidth={2} aria-hidden="true" />
              <Input
                aria-label="Search iOS type names"
                placeholder="Search type names…"
                value={query}
                onFocus={loadNames}
                onValueChange={(value) => {
                  setQuery(value)
                  void loadNames()
                }}
              />
            </label>
            <div aria-live="polite">
              {query &&
                (error ? (
                  <p {...smallText}>
                    Search could not load. Focus the field to try again.
                  </p>
                ) : searching ? (
                  <p {...smallText}>Loading type names…</p>
                ) : (
                  <>
                    <p {...smallText}>
                      {matches.length
                        ? `${matches.length === 30 ? 'First 30' : matches.length} matches`
                        : 'No types found'}
                    </p>
                    <div {...col} style={{ gap: 7, marginTop: 7 }}>
                      {matches.map(([framework, name]) => (
                        <Link
                          key={`${framework}.${name}`}
                          href={referenceURL(framework, name) as any}
                        >
                          <span className="ios-search-name">{name}</span>
                          <small className="ios-search-framework">{framework}</small>
                        </Link>
                      ))}
                    </div>
                  </>
                ))}
            </div>
            <div className="ios-framework-navigation">
              <Button
                className={`${toggleBtn.className} ios-framework-toggle`}
                aria-expanded={expanded}
                aria-controls="ios-frameworks"
                onClick={() => setExpanded(!expanded)}
              >
                Browse frameworks {expanded ? '−' : '+'}
              </Button>
              <nav
                id="ios-frameworks"
                className={expanded ? 'is-expanded' : ''}
                aria-label="Frameworks"
              >
                {groups.map((group) => (
                  <details
                    key={group}
                    open={index.frameworks.some(
                      (f) => f.group === group && pathname.includes(`/${f.name}`)
                    )}
                  >
                    <summary>{group}</summary>
                    <div {...col} style={{ gap: 7, paddingLeft: 13, paddingBlock: 7 }}>
                      {index.frameworks
                        .filter((f) => f.group === group)
                        .map((f) => (
                          <Link
                            key={f.name}
                            href={referenceURL(f.name) as any}
                            aria-current={
                              pathname === referenceURL(f.name) ? 'page' : undefined
                            }
                          >
                            {f.name}
                          </Link>
                        ))}
                    </div>
                  </details>
                ))}
              </nav>
            </div>
            <p className={`${smallText.className} ios-reference-snapshot`}>
              Generated from iOS SDK {index.sdk}. Coverage reflects the bindings in this
              SDK snapshot.
            </p>
          </div>
        </aside>
        <main className="ios-reference-main">
          <Slot />
        </main>
      </div>
    </>
  )
}

export function ReferenceHeader({
  title,
  summary,
}: {
  title: string
  summary?: string
}) {
  return (
    <div {...headerCol}>
      <h1 className="ios-reference-title">{title}</h1>
      {summary && <p {...summaryText}>{summary}</p>}
    </div>
  )
}

export function Coverage({
  entries,
  skipped,
  types,
}: {
  entries: number
  skipped: number
  types?: number
}) {
  const total = entries + skipped
  return (
    <div {...coverageRow}>
      {types !== undefined && (
        <p style={{ margin: 0 }}>
          <b>{types.toLocaleString()}</b> types
        </p>
      )}
      <p style={{ margin: 0 }}>
        <b>{entries.toLocaleString()}</b> callable entries
      </p>
      <p style={{ margin: 0, color: 'var(--color10)' }}>
        {skipped.toLocaleString()} skipped
      </p>
      <p style={{ margin: 0, color: 'var(--color10)' }}>
        {total ? Math.round((entries / total) * 100) : 0}% entry coverage
      </p>
    </div>
  )
}
