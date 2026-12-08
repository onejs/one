---
title: "Navigation"
description: "Navigate between routes with Link, useRouter, useLinkTo, Redirect, useBlocker, and typed href helpers."
---

`Link` and `useRouter` navigate the same way on web and native, and both are typed against your routes.

<RouteTree
  routes={[
    {
      "name": "_layout.tsx",
      "description": "Wraps all routes below"
    },
    {
      "name": "index.tsx",
      "description": "Matches \"/\""
    },
    {
      "name": "blog",
      "children": [
        {
          "name": "index.tsx",
          "description": "Matches \"/blog\""
        },
        {
          "name": "[slug].tsx",
          "description": "Matches \"/blog/hello\""
        }
      ]
    }
  ]}
/>

## Declarative navigation with Link

Use `<Link>` for in-app links. `href` is type-checked against `routes.d.ts`:

```tsx fileName=routes/index.tsx
import { Link } from 'one'

export default function HomePage() {
  return (
    <nav style={{ display: 'flex', gap: 12 }}>
      <Link href="/blog">Blog</Link>
      <Link href="/blog/introducing-one">Introducing One</Link>
    </nav>
  )
}
```

`<Link>` also takes `replace`, `push`, `asChild`, `mask`, `className`, `style` and the anchor attributes `target`, `rel` and `download`. See [`<Link />`](components-Link.md).

## Imperative navigation with useRouter

To navigate from an event handler or after async work, call `useRouter()`:

```tsx
import { useRouter } from 'one'

export function GoToNote({ id }: { id: string }) {
  const router = useRouter()

  return (
    <button type="button" onClick={() => router.push(`/notes/${id}`)}>
      Open note
    </button>
  )
}
```

`router` exposes `push`, `replace`, `navigate`, `back`, `canGoBack`, `dismiss`, `dismissAll`, and `setParams`. See [`useRouter`](hooks-useRouter.md).

## Other navigation helpers

- [`useLinkTo`](hooks-useLinkTo.md) returns a function that navigates to a path.
- [`<Redirect />`](components-Redirect.md) navigates as soon as it renders.
- [`useBlocker`](hooks-useBlocker.md) holds navigation while, for example, a form has unsaved edits.
- [`href()`](helpers-href.md) builds a type-checked path from a route template and params.
- `removeParams(state, keys)` returns a copy of a navigation state with the named params removed at every level.

```ts
import { removeParams } from 'one'

const cleanState = removeParams(state, ['previewToken'])
```
