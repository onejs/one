---
title: useSitemap
---

`useSitemap()` returns your app's route tree: layouts with the routes and layouts under them. Use it for debug screens, route pickers and link previews.

```tsx
import { useSitemap } from 'one'

export default function Sitemap() {
  const sitemap = useSitemap()
  if (!sitemap) return null

  return <SitemapNode node={sitemap} />
}

function SitemapNode({ node }) {
  return (
    <div>
      <p>{node.filename} → {node.href}</p>
      {node.children.map((child) => (
        <SitemapNode key={child.contextKey} node={child} />
      ))}
    </div>
  )
}
```

## Return value

A `SitemapType` rooted at the root layout, or `null` when the app has no route manifest.

```ts
type SitemapType = {
  contextKey: string      // the route file, e.g. './(app)/_layout.tsx'
  filename: string        // short name: '(app)/_layout' for a layout, the path under its layout's folder for a route
  href: string            // the route pattern, e.g. '/(app)/thread/[id]'
  isInitial: boolean      // always false
  isInternal: boolean     // true only for a root added when the app has no root _layout
  isGenerated: boolean    // same as isInternal
  children: SitemapType[] // layouts and routes under this layout
}
```

`href` is the route pattern, with route groups and dynamic segments such as `[id]` and `[...slug]` left in. Fill in params to make a link:

```tsx
const docsHref = node.href.replace('[...slug]', 'getting-started/install')
```

## Related

- [Routing](routing.md)
- [Deep linking](guides-deep-linking.md)
- [Typed routes](routing-typed-routes.md)
