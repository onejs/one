---
title: useMatches
---

`useMatches()` returns the matched routes of the active URL, from the root layout down to the page. Each match has the route's id, path, params and loader data.

Use it to build breadcrumbs from parent routes, read a layout's loader data from a page, or read the page's data from a layout, for example for a table of contents.

## Usage

`loaderData` is typed `unknown`, since a match can come from any route. Give it the type of the loader that produced it:

```tsx
import { useMatches } from 'one'

type PageData = { title?: string }

function Breadcrumbs() {
  const matches = useMatches()

  return (
    <nav>
      {matches.map((match) => (
        <a key={match.routeId} href={match.pathname}>
          {(match.loaderData as PageData | undefined)?.title ?? match.routeId}
        </a>
      ))}
    </nav>
  )
}
```

## Layout data in a page

```tsx
import { useMatches } from 'one'
import type { DocsLayoutData } from './_layout'

// in a page component
function DocsPage() {
  const matches = useMatches()

  // find the docs layout match
  const docsLayout = matches.find((m) => m.routeId.includes('docs/_layout'))
  const navItems = (docsLayout?.loaderData as DocsLayoutData | undefined)?.navItems

  return (
    <div>
      <Sidebar items={navItems} />
      {/* page content */}
    </div>
  )
}
```

## Page data in a layout

```tsx fileName=app/docs/_layout.tsx
import { Slot, useMatches } from 'one'

export async function loader() {
  return {
    navItems: await fetchDocsNav(),
  }
}

export type DocsLayoutData = Awaited<ReturnType<typeof loader>>

type DocsPageData = { headings: { id: string; title: string }[] }

export default function DocsLayout() {
  const matches = useMatches()

  // the last match is the current page
  const pageMatch = matches[matches.length - 1]
  const headings = (pageMatch?.loaderData as DocsPageData | undefined)?.headings

  return (
    <div>
      <Sidebar />
      <main>
        <Slot />
      </main>
      <TableOfContents headings={headings} />
    </div>
  )
}
```

## RouteMatch type

```ts
type RouteMatch = {
  routeId: string // e.g., './docs/_layout.tsx'
  pathname: string // e.g., '/docs/intro'
  params: Record<string, string | string[]> // path params, e.g. { slug: 'intro' }
  loaderData: unknown // the route's loader data, undefined if it has no loader
}
```

## Related hooks

### useMatch

Find one route's match by its route id:

```tsx
import { useMatch } from 'one'
import type { DocsLayoutData } from './docs/_layout'

function Component() {
  // find a specific layout's data
  const docsMatch = useMatch('./docs/_layout.tsx')
  const navItems = (docsMatch?.loaderData as DocsLayoutData | undefined)?.navItems
}
```

It returns `undefined` when that route is not matched.

### usePageMatch

Get the page's match, the last one:

```tsx fileName=components/PageHead.web.tsx
import { Head, usePageMatch } from 'one'

type PageMeta = { title?: string; description?: string }

export function PageHead() {
  const pageMatch = usePageMatch()
  const { title, description } = (pageMatch?.loaderData as PageMeta | undefined) ?? {}

  return (
    <Head>
      <title>{title}</title>
      <meta name="description" content={description} />
    </Head>
  )
}
```

## Where the data comes from

On the server, matches carry the loader data of the request; the client hydrates with the same data. A client navigation to a new URL loads the page and layout loaders together, so layout data is as fresh as page data. Data already loaded for a URL is reused when you return to it; see [when data loads](hooks-useLoader.md#when-data-loads).

## Related

- [Layout loaders](routing-layouts.md#layout-loaders)
- [useLoader](hooks-useLoader.md): the current route's loader data
- [useLoaderState](hooks-useLoaderState.md): loader data with refetch
