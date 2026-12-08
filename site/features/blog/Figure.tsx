import type { ReactNode } from 'react'
import { unwrapText } from '../docs/unwrapText'
import sizes from './figures.json'

// a figure drawn by scripts/blog-figures: one svg for the article column and one for phones
export function Figure({
  name,
  alt,
  children,
}: {
  name: keyof typeof sizes
  alt: string
  children?: ReactNode
}) {
  const { height, narrowHeight } = sizes[name]
  return (
    <figure className="post-figure">
      <picture>
        <source
          media="(max-width: 660px)"
          srcSet={`/blog/${name}-narrow.svg`}
          width={360}
          height={narrowHeight}
        />
        <img
          src={`/blog/${name}.svg`}
          alt={alt}
          width={720}
          height={height}
          loading="lazy"
          decoding="async"
        />
      </picture>
      {children ? <figcaption>{unwrapText(children)}</figcaption> : null}
    </figure>
  )
}
