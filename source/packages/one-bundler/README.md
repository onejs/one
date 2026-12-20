# One compiler plugins

`CompilerPlugin` in `src/types.ts` describes ordered resolution, loading and transformation for each build environment. Resolvers run synchronously. Loaders and transforms may return a value or a promise. File paths, watched files and watched directories are absolute; virtual importers use the `one-virtual:` namespace. A change to a watched directory's entries invalidates the module.

A transform's source map maps its final output to the original source, including previous transforms. `createBunPlugin` exposes those maps, watched files and watched directories by module key. Bun does not compose input maps into build output maps, so a build consuming the adapter must compose them before publishing its maps.

`clientTreeShake`, `environmentAliases`, `environmentGuard`, `imageData`, `importMetaEnvironment`, `importMetaGlob`, `loaderSearchSchemas`, `nativeSource`, `rawResource`, `createUrlResource` and `createWebCss` adapt One behavior to the shared interface. Pass only environment values intended for the target bundle to `importMetaEnvironment`.

`environmentAliases` includes One's platform-specific absorbed packages when they are undeclared by the app. Explicit per-environment aliases take precedence.

`importMetaGlob` expands literal relative, root-relative, TypeScript path alias and globstar patterns, including exclusions, eager imports and named imports. Query strings are passed to the host's resource plugins. `rawResource` handles `?raw` imports and `createUrlResource` handles `?url` imports and direct imports of web assets.

The Bun runtime requires the upstream runtime resolver and CommonJS onLoad fixes for general SSR. `trackModuleGraph` records imports and plugin watched files; its caller owns filesystem watching, cache eviction and route updates.

`createDevSsr` from `@one/bundler/dev-ssr` registers runtime transforms, discovers One routes and exposes a fetch handler. It watches the route tree and imported files, reloads affected modules and refreshes the route table when route files are added, removed or renamed. Pass `watch: false` to disable filesystem watching. An optional `request` hook can return a response before route dispatch or return `undefined` to continue. Pass `client` to include the browser entry and CSS in rendered pages. `close()` stops its watchers. Bun plugins have process lifetime, so run one dev server per process. The caller owns the HTTP listener, client assets and Fast Refresh transport.

Development writes `routes.d.ts` inside the file-route directory or at the project root for configured and flat-root routes. Changes to the routes or imported search schemas regenerate the declarations using One's typed-route generator.

`@one/native-engine/web` composes this handler with the shared module engine, initial SSR styles and a Fast Refresh transport for web development. Server changes refetch loader data for affected pages; changes affecting their layouts reload those pages.

`createWebDevServer` and `buildApp` read the project's `one.config.ts` unless the caller passes `oneOptions` directly. The config default exports `OneProjectOptions`, including `router.root` or `routesDirectory` to explicitly select a file-route directory. The [routing guide](../one-v3/docs/routing.md) describes automatic discovery. One v3 uses the same discovery in native entry generation. Pass the result of `loadProjectRoutes` from `@one/bundler/project-options` as `projectRoutes` when composing the lower-level bundler entry points directly.

For generated iOS apps, `OneProjectOptions` also accepts `nativeCompiler.plugins` for shared compiler hooks and `nativeCompiler.define` for build-time replacements. The same hooks, replacements and `alias.native` or `alias.ios` entries apply in development and release. Apply dependency source patches at install time with Bun's `patchedDependencies`.

Development builds apply One's source inspector transform to web JSX unless its inspector is disabled in `devtools`.

The web development server serves One's development tools and bundles configured browser plugins with the client. Its hot connection carries route errors and source-inspector cursor highlights; the inspector can open source in the configured editor.

Set `web.renderer` in `one.config.ts` to an app-relative module or package export, or pass `renderer` to the web development server or to `buildApp`, to use that module for document rendering and hydration; `one dev`, `one build` and `one export` read the config. The module exports `createApp` for the browser and `createServerApp` for document rendering. Both receive the same routes and setup callback as the built-in One v3 renderer. A DOM renderer can use One's route and loader handling without importing React Native. Editing the renderer or its dependencies reloads affected documents in development.

`buildClient` from `@one/bundler/build-client` builds the web client with Bun, removing route loaders and API routes from the browser bundle. Each dynamic import also preloads the static imports of the chunk it loads, so a lazy chunk arrives in one round trip instead of one per import level. Pass only environment values intended for the browser. Supply its entry URL and any CSS URLs as `client` to `buildServer` to include them in server-rendered pages.

Web development and builds expose `ONE_PUBLIC_` and `EXPO_PUBLIC_` values from the project's `.env` files and process environment to the browser. A One public value also supplies the matching Expo name when the app has not set it. The server can read its runtime environment through `process.env` and `import.meta.env`. Local development and static generation load project `.env` values for server code. Set `skipEnv` to disable One's automatic loading, or pass `clientEnvironment` to supply explicit browser values.

Production builds scan browser JavaScript for secrets. `build.securityScan: 'error'` fails the build when the scan reports a match. The default reports matches as warnings.

`react.compiler` selects files for the Oxc React Compiler in the development and production web client.

Tamagui apps use Tamagui's runtime styles; One runs no Tamagui compiler. An app with a `postcss.config.*` installs `postcss` itself.

Exported async functions that begin with `'use background'` are bundled as browser workers. The development server builds them when requested, and a production build emits them with the browser assets.

`buildApp` from `@one/bundler/build-app` builds both sides into `assets` and `server/server.mjs` and copies the public directory into assets. Rebuilds update public files, and a public file cannot overwrite a generated asset. For SSG routes, Bun runs the page and layout loaders at build time and emits HTML and browser loader assets. Dynamic SSG pages export `generateStaticParams`. SPA pages render in the browser and use the server's loader endpoints. An explicit SSR or SSG layout can render their shell on the server. The result includes the route manifest and static route map under `builtServer`. Set `bun.conditions` in One options to select package exports in both build graphs. Client and server environment values and plugins are supplied separately; `web.plugins.client` and `web.plugins.server` in `one.config.ts` add compiler plugins to those builds, ahead of any passed to `buildApp` or the development server.

Production SSR and SSG routes can hydrate the root layout while the modules for its slot load. The slot keeps its server-rendered content during hydration. Startup still waits for the matched route modules and initial loader data.

Static generation uses up to four Bun processes, limited by the available CPU cores. It uses six at 128 pages and 12 available cores, or eight at 192 pages and 16 available cores. Set `build.concurrency` or override it with `ONE_BUILD_CONCURRENCY`. Set `build.workers: false` to render in the build process, or override it with `ONE_BUILD_WORKERS` set to `0` or `1`.

`buildApp` uses Bun's layout and page stylesheets in each document. It inlines stylesheets with a `.inline.css` input, or all stylesheets for that document with `web.inlineLayoutCSS`. Browser navigation loads the destination stylesheets before rendering the route. CSS from outside the route tree uses the client stylesheet. The project’s PostCSS config runs before Bun bundles CSS, including CSS modules. iOS apps can use those imports and class names in native DOM elements.

`buildServer` from `@one/bundler/build-server` bundles a fetch handler for Node, Bun or workerd as `server.mjs`. When `buildApp` targets Node or Bun, keep the `assets` and `server` directories together at deployment. Node and Bun load server route chunks on demand. If you set `ssr.external`, install those packages alongside the server so the handler can read its assets. A caller can supply an `ASSETS` binding. Workerd requires that binding with `nodejs_compat`, `run_worker_first` and `html_handling` set to `none` for generated HTML. Pass a numeric build cache key and environment values intended for the server. When calling `buildServer` directly, the caller supplies public assets and emits the returned URL assets. The returned source maps are inputs to the output-map composition described above.

Run `node dist/server/serve.mjs` to start a Node build. `HOST` and `PORT` set its listener address. The handler streams precompressed static HTML to browsers that accept Brotli. Setting `web.deploy` to `vercel` emits `.vercel/output` with a Node function and static assets for a prebuilt deploy. Setting it to `cloudflare` bundles for workerd.

For static hosting, publish the `assets` directory with clean HTML URLs and `index.html` as the directory index. Fully static pages and SPA routes with fixed paths have their own HTML files. Server loaders, middleware and API routes require a server deployment.

For an embedded web app, run `bun packages/one-native-engine/src/webCli.ts export --root <app>`.
The output defaults to `dist/static` in the app.
One writes a standalone directory with content-hashed browser bundles. Use a
fresh output directory for each release. Serve a route's HTML file at its clean
URL, and configure the host to serve `__one/spa.html` for dynamic SPA routes.
An SPA can call a separate backend. Its own server loaders require a server.
SSG routes use their build-time loader data.

Use `--base-path /tools/app` if the host mounts the export at that path.
The files on disk still start at the root of the output directory. One prefixes
its asset URLs and router links. App-authored URLs still resolve normally in the
browser, so use imports for assets that should follow the mount path.

Both server paths enable One's environment guards, image metadata imports and loader search schema validation by default. Set `publicDir` when the app's public directory is not `public`.

Server builds and dev SSR tag `use client` exports for loader JSX using One's transform. Web clients discover and register client islands used only by loaders before removing server-only route code. The generated registrations use One's loader JSX registry directly, so a DOM-only renderer can use tagged client components without loading React Native.
