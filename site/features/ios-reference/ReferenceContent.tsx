import { Link, style } from 'one'
import { Button, Input } from 'one/ui'
import { useState } from 'react'
import type {
  DocMember,
  DocSkipped,
} from '../../../../packages/one/codegen/sdk/doc-types'
import { referenceURL } from './ReferenceLayout'

const mutedSmall = style({
  fontSize: 12,
  lineHeight: '18px',
  color: 'var(--color10)',
})

const bodySmall = style({
  margin: 0,
  fontSize: 13,
  lineHeight: '20px',
  color: 'var(--color)',
})

const h2Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 20,
  lineHeight: '28px',
  fontWeight: 600,
  marginTop: 39,
  marginBottom: 13,
})

const h3Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 20,
  lineHeight: '28px',
  fontWeight: 600,
  marginTop: 7,
  marginBottom: 10,
  textTransform: 'none',
  letterSpacing: 0,
})

const actionBtn = style({
  marginTop: 18,
  paddingInline: 14,
  paddingBlock: 8,
  borderRadius: 8,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: 'var(--color6)',
  backgroundColor: { default: 'var(--color2)', hover: 'var(--color3)' },
  color: 'var(--color12)',
  cursor: 'pointer',
})

export function Breadcrumbs({ framework, type }: { framework: string; type?: string }) {
  return (
    <nav aria-label="Breadcrumb" className="ios-reference-breadcrumbs">
      <Link href="/ios-reference">iOS reference</Link> /{' '}
      {type ? (
        <>
          <Link href={referenceURL(framework) as any}>{framework}</Link> / {type}
        </>
      ) : (
        framework
      )}
    </nav>
  )
}

export function Member({ member }: { member: DocMember }) {
  return (
    <article className="ios-reference-member">
      <span {...mutedSmall}>
        {member.kind}
        {member.availability ? `, ${member.availability}` : ''}
      </span>
      <h3 {...h3Style}>{member.name}</h3>
      {member.typescript && (
        <>
          <span {...mutedSmall}>TypeScript</span>
          <pre className="ios-reference-code">
            <code>{member.typescript}</code>
          </pre>
        </>
      )}
      <span {...mutedSmall}>Swift declaration</span>
      <pre className="ios-reference-code">
        <code>{member.signature}</code>
      </pre>
      {member.comment && (
        <p className={`${bodySmall.className} ios-reference-comment`}>{member.comment}</p>
      )}
      {!!member.out?.length && (
        <p {...bodySmall}>
          Omit the output parameters from the call. The result contains <code>$ret</code>{' '}
          and <code>$out</code>, with {member.out.join(', ')} inside <code>$out</code>.
        </p>
      )}
    </article>
  )
}

export function SkippedList({ items }: { items: DocSkipped[] }) {
  const [query, setQuery] = useState('')
  const [limit, setLimit] = useState(30)
  const matches = items.filter((s) =>
    `${s.name} ${s.reason}`.toLowerCase().includes(query.toLowerCase())
  )
  return (
    <section>
      <h2 {...h2Style}>Skipped declarations</h2>
      {items.length ? (
        <>
          <p {...bodySmall} style={{ color: 'var(--color10)', marginBottom: 18 }}>
            {items.length.toLocaleString()} declarations were excluded from these
            bindings. Each reason comes from the generator or the iOS SDK compiler.
          </p>
          <Input
            aria-label="Filter skipped declarations"
            placeholder="Filter declarations or reasons…"
            value={query}
            onValueChange={(v) => {
              setQuery(v)
              setLimit(30)
            }}
          />
          <div aria-live="polite">
            {matches.slice(0, limit).map((s, i) => (
              <div key={`${s.name}-${i}`} className="ios-reference-skipped">
                <p {...bodySmall} style={{ fontWeight: 600 }}>
                  {s.name}
                </p>
                <p {...bodySmall} style={{ color: 'var(--color10)' }}>
                  {s.reason}
                </p>
              </div>
            ))}
            {!matches.length && (
              <p {...bodySmall} style={{ marginTop: 13 }}>
                No matching declarations.
              </p>
            )}
          </div>
          {matches.length > limit && (
            <Button {...actionBtn} onClick={() => setLimit(limit + 50)}>
              Show more ({matches.length - limit} remaining)
            </Button>
          )}
        </>
      ) : (
        <p {...bodySmall} style={{ color: 'var(--color10)' }}>
          No declarations were skipped in this snapshot.
        </p>
      )}
    </section>
  )
}
