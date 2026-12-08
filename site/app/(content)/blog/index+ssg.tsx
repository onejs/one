import { Link, style, useLoader } from 'one'
import { BlogPostMeta } from '~/features/blog/BlogPostMeta'
import { HeadInfo } from '~/features/site/HeadInfo'
import { col, pageTitle } from '~/features/site/styles'

const postList = style({
  marginTop: 24,
  borderTop: '1px solid var(--borderColor)',
})

const postLink = style(col, {
  paddingBlock: 20,
  gap: 6,
  borderBottom: '1px solid var(--borderColor)',
  color: 'var(--color12)',
})

const postTitle = style({
  margin: 0,
  fontFamily: 'var(--font-display)',
  fontSize: { default: 22, sm: 20 },
  lineHeight: '1.35',
  fontWeight: 700,
})

const postDescription = style({
  margin: 0,
  color: 'var(--color11)',
})

export async function loader() {
  const { getAllSiteFrontmatter } = await import('~/features/docs/siteMarkdown')
  const frontmatters = getAllSiteFrontmatter('data/blog')
    .filter((post) => !post.draft)
    .sort(
      (a, b) =>
        (Date.parse(b.publishedAt ?? '') || 0) - (Date.parse(a.publishedAt ?? '') || 0)
    )
  return { frontmatters }
}

export default function BlogIndex() {
  const { frontmatters } = useLoader(loader)

  return (
    <>
      <HeadInfo
        title="Blog"
        description="Releases and engineering notes from the One team."
      />
      <h1 {...pageTitle}>Blog</h1>
      <div {...postList}>
        {frontmatters.map((post) => (
          <article key={post.slug}>
            <Link
              href={`/blog/${post.slug}`}
              className={`${postLink.className} text-underline-none`}
            >
              <h2 {...postTitle}>{post.title}</h2>
              {post.description && <p {...postDescription}>{post.description}</p>}
              <BlogPostMeta {...post} />
            </Link>
          </article>
        ))}
      </div>
    </>
  )
}
