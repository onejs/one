---
title: "Dynamic OpenGraph images"
description: "Generate dynamic social sharing images with One +api.tsx routes and @vercel/og."
---

Open Graph images are the previews shown when a link is shared in social and messaging apps. Generate them per request from an `+api.tsx` route with [`@vercel/og`](https://vercel.com/docs/functions/og-image-generation).

## Setup

Install `@vercel/og`:

```bash
bun add @vercel/og
```

## Basic API route

Create an `+api.tsx` route that returns an `ImageResponse`:

```tsx fileName=routes/api/og+api.tsx
import { ImageResponse } from '@vercel/og'

export async function GET(request: Request) {
  const url = new URL(request.url)
  const title = url.searchParams.get('title') || 'One'

  return new ImageResponse(
    <div
      style={{
        display: 'flex',
        flexDirection: 'column',
        alignItems: 'center',
        justifyContent: 'center',
        width: '100%',
        height: '100%',
        backgroundColor: '#000',
        color: '#fff',
        fontSize: 60,
        fontWeight: 700,
      }}
    >
      {title}
    </div>,
    {
      width: 1200,
      height: 630,
    },
  )
}
```

This serves PNG images at `/api/og?title=...`.

## Reference the image in page metadata

Use `<Head>` and `getURL()` so crawlers get an absolute image URL:

```tsx fileName=routes/blog/[slug].web.tsx
import { getURL, Head, useParams } from 'one'

export default function BlogPost() {
  const { slug } = useParams()
  const title = `Post: ${slug}`
  const ogUrl = `${getURL()}/api/og?title=${encodeURIComponent(title)}`

  return (
    <>
      <Head>
        <meta property="og:image" content={ogUrl} />
        <meta property="og:image:width" content="1200" />
        <meta property="og:image:height" content="630" />
        <meta name="twitter:card" content="summary_large_image" />
        <meta name="twitter:image" content={ogUrl} />
      </Head>
      <article>
        <h1>{title}</h1>
      </article>
    </>
  )
}
```

## Custom fonts

Load fonts once at module scope so every request reuses them. Set up [Node declarations](environment.md#server-module-types) for the file-system and path imports.

```tsx fileName=routes/api/og+api.tsx
import { ImageResponse } from '@vercel/og'
import { readFile } from 'node:fs/promises'
import { join } from 'node:path'

const interBold = readFile(join(process.cwd(), 'public/fonts/Inter-Bold.ttf'))

export async function GET(request: Request) {
  const url = new URL(request.url)
  const title = url.searchParams.get('title') || 'One'

  return new ImageResponse(
    <div
      style={{
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'center',
        width: '100%',
        height: '100%',
        backgroundColor: '#000',
        color: '#fff',
        fontFamily: 'Inter',
        fontSize: 60,
      }}
    >
      {title}
    </div>,
    {
      width: 1200,
      height: 630,
      fonts: [
        {
          name: 'Inter',
          data: await interBold,
          weight: 700,
        },
      ],
    },
  )
}
```

## Background images

Read a local image as a data URI to composite it behind text:

```tsx fileName=routes/api/og+api.tsx
import { ImageResponse } from '@vercel/og'
import { readFile } from 'node:fs/promises'
import { join } from 'node:path'

const bgPromise = readFile(join(process.cwd(), 'public/og-background.png')).then(
  (buf) => `data:image/png;base64,${buf.toString('base64')}`,
)

export async function GET(request: Request) {
  const url = new URL(request.url)
  const title = url.searchParams.get('title') || 'One'
  const bgBase64 = await bgPromise

  return new ImageResponse(
    <div
      style={{
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'center',
        width: '100%',
        height: '100%',
        backgroundImage: `url(${bgBase64})`,
        backgroundSize: 'cover',
      }}
    >
      <div style={{ fontSize: 60, fontWeight: 700, color: '#fff' }}>{title}</div>
    </div>,
    { width: 1200, height: 630 },
  )
}
```

## Caching

Pass `headers` directly in the `ImageResponse` options so CDNs cache the generated PNG:

```tsx fileName=routes/api/og+api.tsx
import { ImageResponse } from '@vercel/og'

export async function GET(request: Request) {
  const url = new URL(request.url)
  const title = url.searchParams.get('title') || 'One'

  return new ImageResponse(
    <div
      style={{
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'center',
        width: '100%',
        height: '100%',
        backgroundColor: '#000',
        color: '#fff',
        fontSize: 60,
      }}
    >
      {title}
    </div>,
    {
      width: 1200,
      height: 630,
      headers: {
        'Cache-Control': 'public, s-maxage=86400, stale-while-revalidate=604800',
      },
    },
  )
}
```

## Local preview

Run `one dev` and open the route directly in your browser:

```text
http://localhost:3000/api/og?title=Hello+One
```
