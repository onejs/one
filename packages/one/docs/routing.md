---
title: "Routing"
description: "Map files to routes, choose how each page renders, load data, and deploy."
---

When `one.config.ts` sets neither `routesDirectory` nor `router.root`, One takes the first of these it finds:

1. A `routes.ts` or `src/routes.ts` file that declares the route tree.
2. A `routes/`, `src/routes/` or `app/` directory of file routes. New projects start with `routes/`.
3. The project root, which supplies `index.tsx` and explicitly named route files. For example, `about.page.tsx` maps to `/about` and `status+api.ts` maps to `/status`. Render suffixes and special files such as `_layout.tsx`, `_middleware.ts`, `+html.tsx`, `+not-found.tsx`, `_commands.ts`, and `_desktop.ts` also work here. Root discovery does not descend into folders and skips ordinary files such as `Button.tsx`.

Set `router.root` or `routesDirectory` to use another file-route directory, and restart `one dev` after switching. Loaders, render modes and navigation work the same in all three.

## File routes

A page default-exports a component. A `_layout.tsx` file wraps the routes below it and uses `Slot` to place the matched child.

| File | URL or role |
| --- | --- |
| `routes/index+ssr.tsx` | `/` |
| `routes/notes/[id]+ssr.tsx` | `/notes/42`, with `id` set to `42` |
| `routes/(account)/settings.tsx` | `/settings`. Groups leave the URL unchanged. |
| `routes/notes/_layout.tsx` | Layout for pages in `/notes` |
| `routes/api/status+api.ts` | HTTP endpoint at `/api/status` |

Dynamic segments use square brackets, and `[...rest]` matches several segments. Use `Link` for in-app links and `useRouter` to navigate from code (`push`, `replace`, `navigate`, `back`, `setParams`). The dev server and `one check` generate `routes.d.ts` beside the route source, which types links and navigation.

## Router hooks, `<Head>`, and document shell

Import these from `one`:

| Category | Exports |
| --- | --- |
| Components | `Link`, `Slot`, `Head` (renders `<title>` and `<meta>` tags into `<head>`). |
| Hooks | `useRouter()`, `usePathname()`, `useParams()`, `useRouteValues()`, `useSearchParams()`, `useSegments()`, `useLoader(loader)`, `useIsFocused()`, `useFocusEffect(cb)`. |
| Server helpers | `redirect(path, status?)`, `setResponseHeaders((headers) => ...)`, `getURL()`. |
| Root HTML shell | A web root layout (`_layout.web.tsx` or `+html.tsx`) can render `<html lang="en"><head>...</head><body><Slot /></body></html>` to set the document language, viewport meta, stylesheets, and shared landmarks. |

## Hidden screens

A screen the user can't see, such as an unselected tab or a screen under a pushed one, behaves according to its `inactive` mode, set in a navigator's `screenOptions` or a screen's `options`:

| Mode | Behavior |
| --- | --- |
| `'keep'` | Stays mounted and live; effects keep running. |
| `'pause'` | Keeps state, scroll position, and native views, cleans up effects until the screen shows again, and defers its updates. Tabs default to `'pause'`. |
| `'unmount'` | Tears the screen down; the next visit starts fresh. |

`useInactive(mode?)` sets the mode from inside a screen at runtime and returns `{ hidden }`, for example `useInactive(uploading ? 'keep' : 'pause')`. The hook beats `options`, which beats `screenOptions`. When several components ask for a mode, the most retaining one wins. Wrap other content in `<InactiveBoundary hidden={...} inactive="pause">` to give it the same behavior.

## Configured routes

Default-export an array of route definitions from `routes.ts`, using the helpers from `one/routes` (also exported from `one`). File and directory references are relative to `routes.ts`; paths are relative to the parent route.

```ts fileName=routes.ts
import { api, route, type RouteConfig } from 'one/routes'

export default [
  route('notes/:id', './routes/notes/[id]+ssr.tsx', { mode: 'ssr' }),
  api('api/status', './routes/api/status+api.ts'),
] satisfies RouteConfig
```

| Helper | Role |
| --- | --- |
| `index(file, options?)` | Page at the current URL |
| `route(path, file, children?)` or `route(path, file, options, children?)` | Page at a path. With children, the component wraps them and renders its `Slot`. |
| `layout(file, children, options?)` | Wraps its children without adding a path segment |
| `group(name, children)` | Groups routes without adding to their public URLs |
| `api(path, file)` | HTTP endpoint with named method exports |
| `middleware(file)` | Middleware for the current branch |
| `document(file)` | Web document for the app |
| `notFound(file)` | 404 page for the current branch |
| `dir(directory)` or `dir(prefix, directory)` | Mounts a file-route directory at the current URL or under a prefix |

Use `:id` or `[id]` for a parameter, `:id?` for an optional parameter, and `*rest` or `[...rest]` for a catch-all. The `mode` option accepts `'ssr'`, `'ssg'`, and `'spa'`. One also reads render and platform suffixes on referenced modules.

## Render modes

| Suffix | Web behavior |
| --- | --- |
| `+ssr` | Renders the page on the server for each request. The browser hydrates the HTML. |
| `+ssg` | Renders HTML and loader data at build time. Supply `generateStaticParams` for dynamic pages. |
| `+spa` | Serves a shell and renders the page in the browser. |

`web.defaultRenderMode` in `one.config.ts` sets the mode for pages without a suffix. It applies to the web only; native routes always render on the device. See [Render modes](render-modes.md).

## Loaders

Export `loader` beside the page and read its result with `useLoader(loader)`. An SSR loader runs per request and can read it. An SSG loader runs at build time, so every request for that page gets the same result. A native TypeScript route fetches its loader data from the server. Return serializable data, and keep secrets on the server. See [Loaders](routing-loader.md).

```tsx fileName=routes/notes/[id]+ssr.tsx
import { useLoader, type LoaderProps } from 'one'

export function loader({ params }: LoaderProps<{ id: string }>) {
  return { title: 'Note ' + params.id }
}

export default function Note() {
  const { title } = useLoader(loader)
  return <h1>{title}</h1>
}
```

## HTTP endpoints

Export a function for each HTTP method the endpoint handles. `createAPIRoute` types the handler's request and route context.

```ts fileName=routes/api/status+api.ts
import { createAPIRoute } from 'one'

export const GET = createAPIRoute(() => Response.json({ ready: true }))
```

## Native routes

A route can have a platform variant such as `settings.ios.tsx`. For a fully native screen, add `settings.swift` (SwiftUI, on iOS and macOS) or `settings.kt` (Compose, on Android) beside the TypeScript routes, and keep a TypeScript route for the targets that still need that URL. A native screen reads its generated route context and loads its own data; loaders belong to TypeScript routes.

## Deploy the web app

`one build` makes a server build for Bun in `dist`; `one serve` serves it locally on `PORT` or `ONE_PORT` (default `3000`) and `HOST` (default `0.0.0.0`).

| Target | Build output |
| --- | --- |
| Bun (default) | Deploy `dist` and run `bun dist/server/serve.mjs`. |
| Node | Build with `one build --target node`, deploy `dist` and run `node dist/server/serve.mjs`. |
| Cloudflare | Set `web.deploy` to `'cloudflare'`, or build with `one build --target workerd`. Use `dist/server/server.mjs` as the Worker entry and bind `dist/assets` as `ASSETS`. |
| Vercel | Set `web.deploy` to `'vercel'`. Deploy the generated `.vercel/output` as a prebuilt deployment. |

When `web.deploy` is set, it decides the server target and `--target` is ignored.

`one export` writes a static site to `dist/static` for SSG pages and SPA shells. Per-request SSR, loaders that run per request, and HTTP endpoints need a server. See [Deployment](guides-deployment.md).
