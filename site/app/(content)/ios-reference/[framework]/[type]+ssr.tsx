import { createRoute, Link, style, useLoader } from 'one'
import {
  Breadcrumbs,
  Member,
  SkippedList,
} from '~/features/ios-reference/ReferenceContent'
import { ReferenceHeader, referenceURL } from '~/features/ios-reference/ReferenceLayout'
import { HeadInfo } from '~/features/site/HeadInfo'

const route = createRoute<'/ios-reference/[framework]/[type]'>()

const h2Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 20,
  lineHeight: '28px',
  fontWeight: 600,
  marginTop: 39,
})

const smallMuted = style({
  margin: 0,
  fontSize: 13,
  lineHeight: '20px',
  color: 'var(--color10)',
})

export const loader = route.createLoader(async ({ params }) => {
  const { getFramework, getType } = await import('~/features/ios-reference/server')
  const doc = await getFramework(params.framework)
  return { framework: doc.name, sdk: doc.sdk, type: getType(doc, params.type) }
})

export default function TypePage() {
  const { framework, sdk, type } = useLoader(loader)
  return (
    <>
      <HeadInfo
        title={`${type.name} | ${framework}`}
        description={`Generated ${framework} API reference for ${type.name}, including members and iOS availability.`}
      />
      <Breadcrumbs framework={framework} type={type.name} />
      <ReferenceHeader title={type.name} />
      <p {...smallMuted}>
        {type.kind}
        {type.availability ? `, ${type.availability}` : ''}, SDK {sdk}
      </p>
      <pre className="ios-reference-code">
        <code>{type.signature}</code>
      </pre>
      {type.comment && (
        <p className="ios-reference-comment" style={{ marginBlock: 18 }}>
          {type.comment}
        </p>
      )}
      <h2 {...h2Style}>
        Members <span style={{ opacity: 0.5 }}>({type.members.length})</span>
      </h2>
      {!type.members.length && (
        <p {...smallMuted} style={{ marginTop: 18 }}>
          This type has no directly callable members in this snapshot. See the framework’s
          skipped declarations for unsupported APIs.
        </p>
      )}
      {type.members.map((member, i) => (
        <Member key={i} member={member} />
      ))}
      <SkippedList items={type.skipped} />
      <p style={{ marginTop: 39 }}>
        <Link href={referenceURL(framework) as any}>All {framework} types →</Link>
      </p>
    </>
  )
}
