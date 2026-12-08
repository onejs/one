import { style } from 'one'
import { authors } from '~/data/authors'
import type { SiteFrontmatter } from '~/features/docs/siteMarkdown'
import { row } from '~/features/site/styles'

const meta = style(row, {
  gap: '4px 16px',
  flexWrap: 'wrap',
  color: 'var(--color11)',
  fontSize: 14,
  lineHeight: '20px',
})

const dateFormat = new Intl.DateTimeFormat('en-US', {
  dateStyle: 'long',
  timeZone: 'UTC',
})

export function BlogPostMeta({ by, publishedAt, readingTime }: SiteFrontmatter) {
  const author = Object.entries(authors).find(([id]) => id === by)?.[1]
  const timestamp = Date.parse(publishedAt ?? '')

  return (
    <div {...meta}>
      {author && <span>{author.name}</span>}
      {Number.isFinite(timestamp) && (
        <time dateTime={publishedAt}>{dateFormat.format(timestamp)}</time>
      )}
      {readingTime && <span>{readingTime.text}</span>}
    </div>
  )
}
