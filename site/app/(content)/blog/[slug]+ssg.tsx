import { createRoute, Link, style, useLoader } from 'one'
import { ChevronLeft } from '~/components/icons'
import { BlogPostMeta } from '~/features/blog/BlogPostMeta'
import { DocsRightSidebar } from '~/features/docs/DocsRightSidebar'
import { HeadInfo } from '~/features/site/HeadInfo'
import { SubTitle } from '~/features/site/SubTitle'
import { pageTitle, row, separator } from '~/features/site/styles'

const route = createRoute<'/blog/[slug]'>()

const backLink = style(row, {
  width: 'fit-content',
  minHeight: 24,
  gap: 6,
  marginBottom: 8,
  color: { default: 'var(--color11)', hover: 'var(--color12)' },
  alignItems: 'center',
  fontSize: 14,
})

export async function generateStaticParams() {
  const { getAllSiteFrontmatter } = await import('~/features/docs/siteMarkdown')
  return getAllSiteFrontmatter('data/blog').map(({ slug }) => ({ slug }))
}

export const loader = route.createLoader(async ({ params }) => {
  const { renderSiteMarkdown } = await import('~/features/docs/siteMarkdown')
  const rendered = await renderSiteMarkdown('data/blog', params.slug)
  if (!rendered) {
    throw new Response('Not found', { status: 404 })
  }
  return {
    frontmatter: rendered.frontmatter,
    content: rendered.content,
    headings: rendered.headings.filter(({ priority }) => priority >= 2 && priority <= 3),
  }
})

export default function BlogPost() {
  const { content, frontmatter, headings } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title={frontmatter.title}
        description={frontmatter.description}
        openGraph={{
          images: [{ url: `/og/${frontmatter.slug}.png`, width: 1200, height: 630 }],
        }}
      />
      <article>
        <header>
          <Link href="/blog" className={`${backLink.className} text-underline-none`}>
            <ChevronLeft size={15} />
            Blog
          </Link>
          <h1 {...pageTitle} style={{ marginBottom: 14 }}>
            {frontmatter.title}
          </h1>
          <SubTitle>{frontmatter.description}</SubTitle>
          <BlogPostMeta {...frontmatter} />
        </header>
        <hr {...separator} />
        {content}
      </article>
      <DocsRightSidebar headings={headings} />
    </>
  )
}
