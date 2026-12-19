---
title: "Server Components"
description: "Render JSX on the server from route loaders for web and native, shipping zero JavaScript for server-only components."
---

A route `loader` can return JSX rendered on the server alongside plain data. `useLoader` revives the returned tree on web and native and loads only the `'use client'` modules it references.

- **Zero client JS for server components**: plain and `async` components rendered inside a loader run only on the server and are stripped from client and native bundles.
- **Works across web and native**: the same server-rendered JSX tree revives on web, iOS, macOS, Android, and Linux.
- **Interactive islands with `'use client'`**: mark interactive components with `'use client'` at the top of their file so the client hydrates only those pieces. The convention is to suffix the name of such components with `*Island`, so they are immediately obvious from their usage sites.

## Returning JSX from a loader

Wrap a JSX tree in `renderJSX` inside any `+ssg` or `+ssr` loader, then render the returned value in your route component:

```tsx fileName=routes/reports/[id]+ssr.tsx
import { renderJSX, useLoader, type LoaderProps } from 'one'
import { SummaryCard } from '../../ui/SummaryCard'
import { BookmarkButtonIsland } from '../../ui/BookmarkButtonIsland'

async function ReportBody({ id }: { id: string }) {
  const report = await loadReportFromDb(id)
  return (
    <article>
      <h1>{report.title}</h1>
      <SummaryCard metrics={report.metrics} />
      <BookmarkButtonIsland reportId={id} />
    </article>
  )
}

export async function loader({ params }: LoaderProps<{ id: string }>) {
  return {
    body: await renderJSX(<ReportBody id={params.id} />),
  }
}

export default function ReportPage() {
  const { body } = useLoader(loader)
  return <main>{body}</main>
}
```

In this example, `ReportBody` and `SummaryCard` execute on the server and ship no JavaScript to the browser or native app. Only `BookmarkButtonIsland` (marked with `'use client'`) ships client code.

## Interactive islands (`'use client'`)

Server components cannot call client-only React hooks such as `useState`, `useEffect`, or `useContext`. Put `'use client'` at the top of any file whose component needs local state, effects, or event handlers:

```tsx fileName=ui/BookmarkButtonIsland.tsx
'use client'

import { useState } from 'react'

export function BookmarkButtonIsland({ reportId }: { reportId: string }) {
  const [saved, setSaved] = useState(false)
  return (
    <button type="button" onClick={() => setSaved((v) => !v)}>
      {saved ? `Bookmarked ${reportId}` : 'Bookmark'}
    </button>
  )
}
```

Props passed from a server component into a `'use client'` component must be serializable (or JSX children rendered by the server).

## Client slots and fallbacks

- **`JSXSlot`**: place `<JSXSlot name="toolbar">...</JSXSlot>` inside a server-rendered tree to leave a named hole the client route can fill with a local component or element.
- **`ClientFallback`**: wrap a `'use client'` island in `<ClientFallback fallback={<StaticPreview />}>` so an older native client that does not ship that client component renders the server fallback cleanly.

## Pairing with Markdown

[`renderMarkdownFile`](markdown.md) in `one/markdown` uses the same JSX pipeline under the hood to parse a Markdown file, resolve allowed server and `'use client'` components, and return the rendered tree from a loader:

```tsx fileName=routes/docs/[slug]+ssg.tsx
import { useLoader, type LoaderProps } from 'one'
import { renderMarkdownFile } from 'one/markdown'

export function loader({ params }: LoaderProps<{ slug: string }>) {
  return renderMarkdownFile(`content/${params.slug}.md`)
}

export default function DocPage() {
  const { content, frontmatter } = useLoader(loader)
  return (
    <article>
      <h1>{String(frontmatter.title ?? '')}</h1>
      {content}
    </article>
  )
}
```

See [Loaders](routing-loader.md) for loader arguments, redirects, caching, and `watchFile`, and [Markdown with components](markdown.md) for Markdown files and streamed component blocks.
