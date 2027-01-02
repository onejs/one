---
title: "Deployment"
description: "Deploy One web apps to Bun, Node, Cloudflare Workers, Vercel, or static hosts from one.config.ts."
---

Choose the deployment target in `one.config.ts` and build with `one build`, or with `one export` for a static host:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    defaultRenderMode: 'ssg',
    deploy: 'node', // 'node' | 'cloudflare' | 'vercel'
  },
  build: {
    securityScan: 'error',
  },
} satisfies OneProjectOptions
```

`build.securityScan: 'error'` fails the build when an API key, bearer token or other secret appears in a client bundle. The default, `'warn'`, only reports it.

## Bun or Node

The default target writes the server to `dist/server/serve.mjs` and static assets to `dist/assets/`. Run it with `one serve`, `bun` or `node`:

```bash
one build
one serve
# or directly:
bun dist/server/serve.mjs
node dist/server/serve.mjs
```

The server listens on `--port`, else `PORT`, else `ONE_PORT`, else `3000`, on `HOST` (default `0.0.0.0`). Set `ONE_SERVER_URL` to the production origin when native apps fetch SSR loaders or server code calls `getURL()`.

Deploy `dist/` to Docker, Fly.io, Railway, Render or any Bun or Node host.

## Cloudflare Workers

Set `web.deploy: 'cloudflare'`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    deploy: 'cloudflare',
  },
} satisfies OneProjectOptions
```

Build and deploy with Wrangler:

```bash
one build
wrangler deploy
```

To run the build on your machine, use `wrangler dev`. `one serve` runs only Bun, Node and Vercel builds.

The build writes the Worker to `dist/server/server.mjs` and static assets to `dist/assets/`. Bind `dist/assets` as `ASSETS` in `wrangler.jsonc`:

```json fileName=wrangler.jsonc
{
  "name": "my-one-app",
  "main": "dist/server/server.mjs",
  "compatibility_date": "2026-01-01",
  "compatibility_flags": ["nodejs_compat"],
  "assets": {
    "directory": "dist/assets",
    "binding": "ASSETS",
    "run_worker_first": true
  }
}
```

In `+api.ts` handlers, read bindings (KV, D1, R2, Durable Objects, secrets) from `worker?.env`, and run work after the response with `worker?.executionCtx?.waitUntil(...)`.

In CI, set `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID` so `wrangler deploy` runs without prompting.

## Vercel

Set `web.deploy: 'vercel'`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  web: {
    deploy: 'vercel',
  },
} satisfies OneProjectOptions
```

Add `vercel.json` at the project root:

```json fileName=vercel.json
{
  "framework": null,
  "cleanUrls": true,
  "buildCommand": "bun run build",
  "installCommand": "bun install"
}
```

`one build` writes a Build Output API v3 bundle to `.vercel/output/`. Deploy it through Vercel's Git integration or the Vercel CLI:

```bash
one build
vercel deploy --prebuilt --prod
```

Set `ONE_SERVER_URL` in the project's environment variables when native apps fetch SSR loaders or server code calls `getURL()`.

## Static hosting

An app with only `+ssg` and `+spa` routes, and no middleware, `+api.ts` endpoints or loaders that run per request, exports to static files:

```bash
one export
```

Upload `dist/static/` (or the folder given to `--outdir`) to Cloudflare Pages, Netlify, GitHub Pages, S3 and CloudFront, or any CDN.
