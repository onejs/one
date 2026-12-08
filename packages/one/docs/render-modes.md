---
title: "Render modes"
description: "Choose SSG, SSR, SPA, or API rendering per route, per folder, or globally in one.config.ts."
---

Each route chooses how it renders on the web: at build time (`ssg`), per request (`ssr`), in the browser (`spa`), or as an HTTP endpoint (`api`).

`one.config.ts` sets the mode for routes without a suffix:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    defaultRenderMode: 'ssg', // 'ssg' | 'ssr' | 'spa'
  },
} satisfies OneProjectOptions
```

A `+` suffix on a file overrides it:

- `route+ssg.tsx`: matches `/route`, pre-rendered at build time
- `route+ssr.tsx`: matches `/route`, rendered on the server per request
- `route+spa.tsx`: matches `/route`, renders in the browser
- `route+api.ts`: matches `/route`, HTTP endpoint

## Layout render modes

Layouts accept the same mode suffixes:

- `_layout+ssg.tsx`: layout HTML is pre-rendered at build time
- `_layout+ssr.tsx`: layout HTML is rendered per request
- `_layout.tsx`: client-rendered by default unless paired with a server-rendered page

When an `+spa` page sits inside a `_layout+ssg.tsx` or `_layout+ssr.tsx` layout, One renders the layout shell (navigation, head tags, critical CSS) on the server while the page body renders in the browser.

```text
routes/
├── _layout+ssg.tsx      # Static shell rendered at build time
├── dashboard+spa.tsx    # Client-rendered page inside the static shell
└── settings+spa.tsx
```

## Folder-level render modes

A suffix on a folder applies to every route inside it:

```text
routes/
├── dashboard+ssr/       # All child routes default to SSR
│   ├── index.tsx        # SSR
│   ├── analytics.tsx    # SSR
│   └── settings+spa.tsx # File suffix overrides to SPA
├── blog+ssg/
│   ├── index.tsx        # SSG
│   └── [slug].tsx       # SSG
└── api+api/
    ├── users.ts         # API route at /api/users
    └── posts.ts         # API route at /api/posts
```

The most specific wins:

1. File suffix (`settings+spa.tsx`)
2. Innermost folder suffix (`dashboard+ssr/reports+ssg/monthly.tsx`)
3. `web.defaultRenderMode` in `one.config.ts`

Folder suffixes are stripped from URLs (`dashboard+ssr/analytics.tsx` serves `/dashboard/analytics`). Layouts do not inherit folder render modes.

## Modes explained

Render modes apply to the web. On iOS, macOS, Android and Linux, routes render on the device, and TypeScript SSR loaders fetch their data from your server at `ONE_SERVER_URL`.

### SSG (Static Site Generation)

Renders HTML, CSS and loader data at build time, for pages a CDN can serve as files: docs, marketing pages, blogs. A dynamic SSG route (`[slug]+ssg.tsx`) must export `generateStaticParams()`. SSG pages hydrate in the browser, so interactive controls work after load.

### SSR (Server-Side Rendering)

Runs the route's `loader` and renders HTML on every request. Use it for per-user pages, routes behind sign-in (with `redirect()`), and data that changes often. Add `setResponseHeaders()` for CDN caching and [ISR](guides-isr.md).

### SPA (Single-Page Application)

Serves a small shell and renders the route in the browser, for local-first workspaces, editors and dashboards that live on the client. Put it under a `_layout+ssg.tsx` to show the app's chrome before the page loads.

### API

An HTTP endpoint with a handler per method (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `HEAD`, `OPTIONS`) or one default handler. See [API routes](routing-api-routes.md).
