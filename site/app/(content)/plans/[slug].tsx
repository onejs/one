import { createRoute, style, useLoader } from 'one'
import { DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import { HeadInfo } from '~/features/site/HeadInfo'
import { nbspLastWord, SubTitle } from '~/features/site/SubTitle'

const route = createRoute<'/plans/[slug]'>()

const pageTitle = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 48,
  lineHeight: '58px',
  letterSpacing: -1.5,
  fontWeight: 700,
  color: 'var(--color)',
  marginTop: 7,
  marginBottom: 18,
  textWrap: 'balance',
})

export async function generateStaticParams() {
  const { getAllSiteFrontmatter } = await import('~/features/docs/siteMarkdown')
  return getAllSiteFrontmatter('data/plans').map(({ slug }) => ({ slug }))
}

export const loader = route.createLoader(async ({ params }) => {
  const { renderSiteMarkdown } = await import('~/features/docs/siteMarkdown')
  const rendered = await renderSiteMarkdown('data/plans', params.slug)
  if (!rendered) {
    throw new Response('Not found', { status: 404 })
  }
  const { getExcerpt } = await import('~/features/docs/getExcerpt')
  return {
    frontmatter: rendered.frontmatter,
    content: rendered.content,
    headings: rendered.headings,
    slug: params.slug,
    excerpt: rendered.frontmatter.description
      ? undefined
      : getExcerpt('data/plans', params.slug),
  }
})

export default function PlanPage() {
  const { content, frontmatter, headings, slug, excerpt } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title={`${frontmatter.title || frontmatter.description}`}
        description={frontmatter.description}
        excerpt={excerpt}
        openGraph={{
          images: [{ url: `/og/plans/${slug}.png`, width: 1200, height: 630 }],
        }}
      />

      <h1 {...pageTitle}>{nbspLastWord(frontmatter.title || '')}</h1>
      {!!frontmatter.description && (
        <SubTitle>{nbspLastWord(frontmatter.description || '')}</SubTitle>
      )}
      {content}
      <DocsRightSidebar headings={headings} />
    </>
  )
}
