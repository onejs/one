import { createRoute, Link, style, useLoader } from 'one'
import { Input } from 'one/ui'
import { useState } from 'react'
import {
  Breadcrumbs,
  Member,
  SkippedList,
} from '~/features/ios-reference/ReferenceContent'
import {
  Coverage,
  ReferenceHeader,
  referenceURL,
} from '~/features/ios-reference/ReferenceLayout'
import { HeadInfo } from '~/features/site/HeadInfo'

const route = createRoute<'/ios-reference/[framework]'>()

const h2Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 20,
  lineHeight: '28px',
  fontWeight: 600,
  marginBottom: 18,
})

const smallMuted = style({
  margin: 0,
  fontSize: 12,
  lineHeight: '18px',
  color: 'var(--color10)',
})

export const loader = route.createLoader(async ({ params }) => {
  const { getFramework } = await import('~/features/ios-reference/server')
  const doc = await getFramework(params.framework)
  return {
    ...doc,
    declarations: doc.declarations.map(({ name, kind, availability }) => ({
      name,
      kind,
      availability,
    })),
  }
})

export default function FrameworkPage() {
  const doc = useLoader(loader)
  const [query, setQuery] = useState('')
  const types = doc.declarations.filter((t) =>
    t.name.toLowerCase().includes(query.toLowerCase())
  )
  return (
    <>
      <HeadInfo title={`${doc.name} iOS API reference`} description={doc.summary} />
      <Breadcrumbs framework={doc.name} />
      <ReferenceHeader title={doc.name} summary={doc.summary} />
      <Coverage {...doc} />
      <p {...smallMuted} style={{ marginBottom: 32 }}>
        Generated from iOS SDK {doc.sdk}. Availability is shown on each declaration;
        permissions and entitlements still apply.
      </p>
      <h2 {...h2Style}>Types</h2>
      <Input
        aria-label={`Filter ${doc.name} types`}
        placeholder="Filter types in this framework…"
        value={query}
        onValueChange={setQuery}
      />
      <div className="ios-reference-types">
        {types.map((t) => (
          <Link key={t.name} href={referenceURL(doc.name, t.name) as any}>
            <p style={{ margin: 0, fontSize: 14, fontWeight: 600 }}>{t.name}</p>
            <p {...smallMuted}>
              {t.kind}
              {t.availability ? `, ${t.availability}` : ''}
            </p>
          </Link>
        ))}
      </div>
      {!types.length && <p>No matching types.</p>}
      {!!doc.globals.length && (
        <section>
          <h2 {...h2Style}>Functions and constants</h2>
          {doc.globals.map((m, i) => (
            <Member key={i} member={m} />
          ))}
        </section>
      )}
      <SkippedList items={doc.omissions} />
    </>
  )
}
