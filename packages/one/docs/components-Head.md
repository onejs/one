---
title: "<Head />"
description: "Set per-page document title, meta tags, Open Graph metadata, and head links from any route."
---

`<Head />` holds a page's `<title>`, `<meta>` and `<link>` tags. On web it renders its children in place and React moves those tags into the document `<head>`, during server rendering and on the client. On native it renders nothing.

Those are web elements, so use `<Head />` in a `.web.tsx` file: a web route variant like the one below, a web layout, or a web-only component.

```tsx fileName=routes/blog/[slug]+ssg.web.tsx
import { Head, useLoader, type LoaderProps } from 'one'

export async function loader({ params }: LoaderProps<{ slug: string }>) {
  return {
    title: `Post ${params.slug}`,
    excerpt: 'Summary of the post.',
  }
}

export default function BlogPost() {
  const { title, excerpt } = useLoader(loader)

  return (
    <>
      <Head>
        <title>{title}</title>
        <meta name="description" content={excerpt} />
        <meta property="og:title" content={title} />
        <meta property="og:description" content={excerpt} />
      </Head>

      <article>
        <h1>{title}</h1>
        <p>{excerpt}</p>
      </article>
    </>
  )
}
```

## Reusable head wrapper

Put shared title and Open Graph tags in one component:

```tsx fileName=components/HeadInfo.web.tsx
import { Head } from 'one'

export function HeadInfo({
  title,
  description,
  image,
}: {
  title: string
  description?: string
  image?: string
}) {
  const fullTitle = `${title} | My App`
  return (
    <Head>
      <title>{fullTitle}</title>
      {description && <meta name="description" content={description} />}
      <meta property="og:title" content={fullTitle} />
      {description && <meta property="og:description" content={description} />}
      {image && <meta property="og:image" content={image} />}
    </Head>
  )
}
```

See [Dynamic OpenGraph Images](guides-open-graph.md) to generate preview images.
