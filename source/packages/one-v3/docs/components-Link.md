---
title: "<Link />"
description: "Type-checked cross-platform navigation link with prefetching, search params, URL masking, and anchor props."
---

`<Link />` renders an `<a>` on web and a pressable `Text` with the link role on iOS, macOS, Android, and Linux. Its `href` is type-checked against your generated `routes.d.ts`.

```tsx
import { Link } from 'one'

export function Nav() {
  return (
    <nav style={{ display: 'flex', gap: 12 }}>
      <Link href="/">Home</Link>
      <Link href="/docs/quick-start">Quick start</Link>
      <Link href="/products" searchParams={{ page: 2 }}>
        Page 2
      </Link>
    </nav>
  )
}
```

A plain press navigates: it pushes a new screen unless the destination is already in the history, in which case it goes back to it. On web, a click with Cmd, Ctrl, Shift or Alt held, a `target` other than `_self`, `download`, or an `href` that matches no route is left to the browser.

## Props

| Prop | Type | Description |
| --- | --- | --- |
| `href` | `Href` | Route path, `{ pathname, params }` object, or external URL. |
| `replace` | `boolean` | Replace the current history entry. |
| `push` | `boolean` | Always push a new entry. |
| `asChild` | `boolean` | Put the link's props and press handler on its single child element instead of rendering its own. |
| `searchParams` | `Record<string, string \| number \| boolean \| null \| undefined \| readonly (...)[]>` | Merged into the query of `href`. `null` or `undefined` removes a key; an array writes the key once per value. |
| `onClick` | `(event) => void` | Runs before navigation. `event.preventDefault()` cancels it. |
| `disabled` | `boolean` | Web: sets `aria-disabled` and ignores clicks. |
| `mask` | `Href` | Web only: the URL shown in the address bar instead of `href`. |
| `prefetch` | `boolean \| 'code'` | On web, `'code'` fetches the page code and styles without its data. Use `false` to skip prefetching. |
| `scroll` | `boolean` | Web only: `false` keeps the scroll position after navigating. |

On web, every other `<a>` prop (`className`, `style`, `target`, `rel`, `download`, `aria-*`) passes through to the anchor. On native, `style` takes text styles.

To type-check search params against the destination's [`useSearchParams(schema)`](hooks-useSearchParams.md#typed-search-params), pass them in `href` as `{ pathname, params }`; the `searchParams` prop is not checked against the schema.

## Prefetching

On web, One prefetches the route module and loader data of same-origin links before they are clicked. Set the trigger with `web.linkPrefetch` in `one.config.ts`:

| Value | Prefetches |
| --- | --- |
| `'intent'` (default) | On hover, and links in the path of a moving mouse pointer |
| `'hover'` | On hover |
| `'viewport'` | Links scrolled into view |
| `false` | Nothing |

This applies to every `<a href>` on the page, not only `<Link>`. Links with a `target` other than `_self`, `download`, `rel="external"`, or `prefetch={false}` are skipped.

For a list of items that share a page, use `prefetch="code"` to download its code and styles once. One waits until you open an item to request its loader data. This uses the site's trigger and skips the download when the browser reports that data saver is on.

```tsx
<nav>
  <Link href="/items/1" prefetch="code">First item</Link>
  <Link href="/items/2" prefetch="code">Second item</Link>
</nav>
```

A route is ready once its code, loader data and stylesheets have loaded, from a prefetch or an earlier visit. Prefetching downloads a route's stylesheets without applying them. A press on a ready route commits during the press, so the next screen paints on the next frame. A press on a route that isn't ready keeps the current screen until the route loads.

## URL masking

On web, `mask` shows a different URL in the address bar while rendering `href`, for example a modal route that should read as the item's own page. Back and forward restore the masked entry.

```tsx
<Link href="/photos/5/modal" mask="/photos/5">
  View photo
</Link>
```
