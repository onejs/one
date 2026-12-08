import { Link, style } from 'one'
import index from '~/data/ios-reference/index.json'
import { ReferenceHeader, referenceURL } from '~/features/ios-reference/ReferenceLayout'
import { HeadInfo } from '~/features/site/HeadInfo'
import { col } from '~/features/site/styles'

const h2Style = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 20,
  lineHeight: '28px',
  fontWeight: 600,
  marginBottom: 18,
})

const cardStyle = style(col, {
  padding: 18,
  gap: 7,
  borderWidth: 1,
  borderStyle: 'solid',
  borderColor: { default: 'var(--color5)', hover: 'var(--color8)' },
  backgroundColor: { default: 'transparent', hover: 'var(--color2)' },
  borderRadius: 9,
  textDecoration: 'none',
})

const cardName = style({
  fontSize: 16,
  lineHeight: '22px',
  fontWeight: 600,
  overflowWrap: 'anywhere',
  color: 'var(--color)',
})

const smallMuted = style({
  margin: 0,
  fontSize: 12,
  lineHeight: '18px',
  color: 'var(--color10)',
})

export default function IOSReferenceIndex() {
  const groups = index.groups
  return (
    <>
      <HeadInfo
        title="iOS API reference"
        description="Browse generated iOS framework bindings, type declarations and coverage in One."
      />
      <ReferenceHeader
        title="iOS API reference"
        summary="Explore the iOS SDK from TypeScript. Browse frameworks, find a type, and see exactly which APIs the generated bindings support."
      />
      <p style={{ marginBottom: 32, color: 'var(--color10)' }}>
        {index.frameworks.length} frameworks from iOS SDK {index.sdk}.{' '}
        <Link href="/docs/guides-ios-apis">Start with Calling iOS APIs ↗</Link>
      </p>
      {groups.map((group) => (
        <section key={group}>
          <h2 {...h2Style}>{group}</h2>
          <div className="ios-reference-grid">
            {index.frameworks
              .filter((f) => f.group === group)
              .map((f) => (
                <Link
                  key={f.name}
                  href={referenceURL(f.name) as any}
                  className={`${cardStyle.className} ios-reference-card`}
                >
                  <span {...cardName}>{f.name}</span>
                  <p
                    {...smallMuted}
                    style={{
                      display: '-webkit-box',
                      WebkitLineClamp: 2,
                      WebkitBoxOrient: 'vertical',
                      overflow: 'hidden',
                    }}
                  >
                    {f.summary}
                  </p>
                  <p style={{ margin: 0, fontSize: 12, lineHeight: '18px' }}>
                    {f.types.toLocaleString()} types, {f.entries.toLocaleString()}{' '}
                    entries, {f.skipped.toLocaleString()} skipped
                  </p>
                  <p {...smallMuted}>
                    {f.entries + f.skipped
                      ? Math.round((f.entries / (f.entries + f.skipped)) * 100)
                      : 0}
                    % entry coverage
                  </p>
                </Link>
              ))}
          </div>
        </section>
      ))}
      <p {...smallMuted}>
        Framework categories follow{' '}
        <a href="https://developer.apple.com/documentation/technologies">
          Apple’s documentation catalog
        </a>
        . Entry coverage counts generated call bindings against call bindings plus skipped
        declarations, rather than all Swift symbols.
      </p>
    </>
  )
}
