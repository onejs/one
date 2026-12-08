import { createRoute, useLoader } from 'one'
import { DocsPageHeader } from '~/features/docs/DocsPageHeader'
import { DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import { HeadInfo } from '~/features/site/HeadInfo'

const route = createRoute<'/docs/[slug]'>()

export async function generateStaticParams() {
  const { getAllSiteFrontmatter } = await import('~/features/docs/siteMarkdown')
  return getAllSiteFrontmatter('data/docs').map(({ slug }) => ({ slug }))
}

export const loader = route.createLoader(async ({ params }) => {
  const { renderSiteMarkdown } = await import('~/features/docs/siteMarkdown')
  const rendered = await renderSiteMarkdown('data/docs', params.slug)
  if (!rendered) {
    throw new Response('Not found', { status: 404 })
  }
  const { getExcerpt } = await import('~/features/docs/getExcerpt')
  return {
    frontmatter: rendered.frontmatter,
    content: rendered.content,
    rawMarkdown: rendered.rawMarkdown,
    headings: rendered.headings,
    slug: params.slug,
    excerpt: rendered.frontmatter.description
      ? undefined
      : getExcerpt('data/docs', params.slug),
  }
})

export function DocCorePage() {
  const { content, rawMarkdown, frontmatter, headings, slug, excerpt } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title={`${frontmatter.title || frontmatter.description}`}
        description={frontmatter.description}
        excerpt={excerpt}
        openGraph={{
          images: [{ url: `/og/docs/${slug}.png`, width: 1200, height: 630 }],
        }}
      />

      {!frontmatter.hideTitle && (
        <DocsPageHeader
          pathname={`/docs/${slug}`}
          title={frontmatter.title}
          description={frontmatter.description}
          rawMarkdown={rawMarkdown}
          platforms={frontmatter.platforms}
        />
      )}
      {content}
      <DocsRightSidebar headings={headings} />
    </>
  )
}
