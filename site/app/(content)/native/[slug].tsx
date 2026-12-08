import { createRoute, useLoader } from 'one'
import { DocsPageHeader } from '~/features/docs/DocsPageHeader'
import { DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import { HeadInfo } from '~/features/site/HeadInfo'

const route = createRoute<'/native/[slug]'>()

export async function generateStaticParams() {
  const { getAllSiteFrontmatter } = await import('~/features/docs/siteMarkdown')
  return getAllSiteFrontmatter('data/native')
    .map(({ slug }) => slug)
    .filter((slug) => slug !== 'overview')
    .map((slug) => ({ slug }))
}

export const loader = route.createLoader(async ({ params }) => {
  const { renderSiteMarkdown } = await import('~/features/docs/siteMarkdown')
  const rendered = await renderSiteMarkdown('data/native', params.slug)
  if (!rendered) {
    throw new Response('Not found', { status: 404 })
  }
  return {
    frontmatter: rendered.frontmatter,
    content: rendered.content,
    rawMarkdown: rendered.rawMarkdown,
    headings: rendered.headings,
    slug: params.slug,
  }
})

export function NativeDocPage() {
  const { content, rawMarkdown, frontmatter, headings, slug } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title={`${frontmatter.title || frontmatter.description}`}
        description={frontmatter.description}
        openGraph={{
          images: [{ url: `/og/native/${slug}.png`, width: 1200, height: 630 }],
        }}
      />

      {!frontmatter.hideTitle && (
        <DocsPageHeader
          pathname={`/native/${slug}`}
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
