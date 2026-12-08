import { useLoader } from 'one'
import { DocsPageHeader } from '~/features/docs/DocsPageHeader'
import { DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import { HeadInfo } from '~/features/site/HeadInfo'

export const loader = async () => {
  const { renderSiteMarkdown } = await import('~/features/docs/siteMarkdown')
  const rendered = await renderSiteMarkdown('data/native', 'overview')
  if (!rendered) {
    throw new Response('Not found', { status: 404 })
  }
  return {
    frontmatter: rendered.frontmatter,
    content: rendered.content,
    rawMarkdown: rendered.rawMarkdown,
    headings: rendered.headings,
  }
}

export default function NativeOverviewPage() {
  const { content, rawMarkdown, frontmatter, headings } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title={`${frontmatter.title || frontmatter.description}`}
        description={frontmatter.description}
        openGraph={{
          images: [{ url: '/og/native/overview.png', width: 1200, height: 630 }],
        }}
      />

      {!frontmatter.hideTitle && (
        <DocsPageHeader
          pathname="/native"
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
