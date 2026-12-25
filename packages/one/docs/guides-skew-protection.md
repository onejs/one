---
title: "Skew protection"
description: "Recover automatically when open web sessions request stale asset chunks after a new deployment."
---

After a deploy, open tabs still refer to the previous build's hashed chunks. Without skew protection, navigating to a route whose chunk is gone fails and leaves the page broken.

A chunk's name comes from its contents alone, so a chunk your change did not touch keeps its name across deploys and open tabs keep loading it. Only changed chunks get new names.

Skew protection is on by default: a tab that hits a missing chunk reloads onto the new deployment.

## Configuration

Set it with `web.skewProtection`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    skewProtection: true, // true (default) | 'proactive' | false
  },
} satisfies OneProjectOptions
```

## Error recovery

When a route's chunk still fails to load after three retries, half a second apart, One loads the destination as a full page; a failure outside a navigation reloads the current page. With no connection, or a server that does not answer, the page stays and the load rejects. Failed scripts, module preloads and stylesheets at startup recover the same way. The reload adds a `__one_skew` query parameter to bypass cached HTML, and removes it from the address bar once the page starts. A link tapped before startup still opens if the app's scripts fail. At most one recovery runs per 10 seconds (kept in `sessionStorage`), so a broken deploy cannot loop.

## Proactive version polling

`one build` writes the build's version to `version.json`. With `skewProtection: 'proactive'`, the browser also fetches it every two minutes:

1. When the deployed version differs from the running one, One marks the tab stale and dispatches a `one-version-update` event on `window`, with the new version in `detail.version`.
2. The next navigation, by link, router or the back button, loads as a full page on the new deployment.

To show a "New version available" banner, listen for the event in a `.web.ts` module:

```ts fileName=lib/versionNotice.web.ts
export function watchVersionUpdates(onUpdate: (version?: string) => void) {
  const handler = (event: Event) => {
    if (event instanceof CustomEvent) onUpdate(event.detail?.version)
  }
  window.addEventListener('one-version-update', handler)
  return () => window.removeEventListener('one-version-update', handler)
}
```

## Resilient lazy helpers

The retry helpers are exported from `one`:

| Helper | Behavior |
| --- | --- |
| `lazyWithRetry(loader, options?)` | `React.lazy` that retries a failed load before React caches the rejection. |
| `loadWithRetry(loader, options?)` | Retries an async load (by default 3 more times, 500 ms apart, set with `attempts` and `delayMs`), then starts skew recovery if the last error was a chunk-load error and the server answers. Otherwise it rejects with that error. |
| `isChunkLoadError(error)` | Returns whether an error is a browser chunk-load failure. |
| `handleSkewError(destination?)` | Starts the guarded recovery, loading `destination` or reloading the page. Returns `false` when the guard blocks it. |

```tsx
import { lazyWithRetry } from 'one'
import { Suspense } from 'react'

const SettingsPanel = lazyWithRetry(() => import('../components/SettingsPanel'))

export function SettingsRoute() {
  return (
    <Suspense fallback={null}>
      <SettingsPanel />
    </Suspense>
  )
}
```

## CDN caching compatibility

Hashed entries, chunks, stylesheets and imported files live under `/c/` (`/<base-path>/c/` with a base path). Serve it with `Cache-Control: public, max-age=31536000, immutable`, and keep old files there across deploys so older pages can still load their assets.

One serves SSG and SPA HTML with `Cache-Control: public, max-age=0, must-revalidate, s-maxage=60, stale-while-revalidate=120` and SSR HTML with `no-cache`, and marks recovery responses and missing files `no-store`. Include the query string in your CDN's HTML cache key, or bypass the HTML cache for requests with `__one_skew`. `setResponseHeaders()` overrides the policy for a route.
