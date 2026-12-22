---
title: "Configuration"
description: "Complete reference for one.config.ts options covering routing, web rendering, styling, native apps, Bun plugins, and build settings."
---

`one.config.ts` in the project root default-exports the project's options. Check them with `satisfies OneProjectOptions`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  routesDirectory: 'routes',
  web: {
    defaultRenderMode: 'ssr',
    deploy: 'node',
  },
  app: { name: 'MyApp' },
  native: {
    app: {
      ios: { bundleId: 'com.example.myapp' },
      android: { applicationId: 'com.example.myapp' },
    },
  },
} satisfies OneProjectOptions
```

The file is optional. Without it, One finds routes in `routes.ts`, `routes/`, `app/` or the project root and uses the defaults below.

## Top-level options

| Option | Type | Description |
| --- | --- | --- |
| `app` | `object` | The app's name, deep link scheme, URL, version, icon and its own `meta`, shared by every platform. |
| `routesDirectory` | `string` | The folder of file routes, instead of finding `routes/` or `app/`. |
| `router` | `object` | Route discovery, ignored files, deep linking, route restoration, and typed routes. |
| `alias` | `object` | Module path aliases per platform or per compiler environment. |
| `setupFile` | `string \| object` | A module that runs before app code, everywhere or per environment. |
| `style` | `{ media: Record<string, string> }` | Named media queries for `style()`. |
| `react` | `{ compiler?: ... }` | Where the React Compiler runs. |
| `web` | `object` | Renderer (`'dom' \| 'canvas'`), default render mode, deploy target, redirects, prefetch, sitemap, skew protection. |
| `native` | `false \| object` | Native-only app settings, native CSS, the React Native host and Android modules. |
| `devtools` | `boolean \| object` | Dev overlay, Source Inspector, editor command, SEO preview and plugins. |
| `server` | `object` | Dev server `host`, `port` and `https`. |
| `ssr` | `{ external?: readonly string[] }` | Packages left out of the SSR bundle. |
| `bun` | `{ conditions?: string[]; plugins?: readonly BunPlugin[] }` | Extra export conditions and Bun plugins. |
| `build` | `object` | Static generation concurrency and workers, and the client secret scan. |
| `data` | `{ schema?: string; migrations?: string }` | Where `one data` finds the [schema and migrations](data.md). |
| `skipEnv` | `boolean` | Skip loading `.env` files. |
| `environmentGuards` | `{ disabled?: boolean; disableGuards?: ... }` | Turn off the `server-only`, `client-only`, `web-only` and `native-only` import guards, or some of them. |
| `typegpu` | `boolean` | Compile TypeGPU shader functions. |
| `config` | `{ tsConfigPaths?: boolean \| { ignoreConfigErrors?: boolean } }` | Resolve `paths` aliases from `tsconfig.json`. |
| `nativeCompiler` | `object` | Native compiler `define` constants, iOS Nitro modules and compiler plugins. |

## app

The app's identity on every platform. Native builds take their display name, URL scheme, marketing version and home screen icon from it, and app code reads it through [`One.AppInfo`](native/app-info.md) on web, server and native:

```ts fileName=one.config.ts
export default {
  app: {
    name: 'My App',
    scheme: 'myapp',
    url: 'https://app.example.com',
    version: '1.0.0',
    icon: './assets/icon.png',
    meta: { tagline: 'Plans that keep up with you.' },
  },
} satisfies OneProjectOptions
```

| Option | Description |
| --- | --- |
| `app.name` | The display name. The native executable takes its letters, digits and underscores, so it must start with a letter. |
| `app.scheme` | The deep link scheme, registered on iOS and Android and merged with `router.linking.scheme`. |
| `app.icon` | A square image drawn on white, or `{ source, backgroundColor, dark?, tinted? }` for its own ground and the iOS dark and tinted appearances. Without it, the app shows the One icon. |
| `app.meta` | The app's own JSON values. `One.AppInfo.meta` takes their type from this config through the generated route types. |

## router

```ts fileName=one.config.ts
export default {
  router: {
    root: 'routes',
    ignoredRouteFiles: ['**/*.test.ts', '**/*.stories.tsx'],
    linking: {
      scheme: 'myapp',
      prefixes: ['https://example.com'],
    },
    restore: true,
    experimental: {
      typedRoutesGeneration: 'runtime', // false | 'type' | 'runtime'
    },
  },
} satisfies OneProjectOptions
```

| Option | Description |
| --- | --- |
| `root` | The folder of file routes, like `routesDirectory`, which wins when both are set. |
| `ignoredRouteFiles` | Glob patterns that are never routes. |
| `linking` | URL schemes and universal link prefixes for native deep links. |
| `restore` | Reopen the route the app was on after a reload or relaunch. |
| `experimental.typedRoutesGeneration` | Add `RouteType` (`'type'`) or `createRoute` (`'runtime'`) to each new route file. |

## web

```ts fileName=one.config.ts
export default {
  web: {
    renderer: 'dom', // 'dom' | 'canvas' (Stage worker renderer)
    defaultRenderMode: 'ssg', // 'ssg' | 'ssr' | 'spa'
    deploy: 'node', // 'node' | 'cloudflare' | 'vercel' | { target, url? }
    inlineLayoutCSS: true,
    hydrate: 'paint', // 'load' | 'paint' | 'intent'
    linkPrefetch: 'intent', // false | 'hover' | 'viewport' | 'intent'
    skewProtection: true, // boolean | 'proactive'
    redirects: [
      { source: '/old', destination: '/new', permanent: true },
    ],
    sitemap: {
      baseUrl: 'https://example.com',
      priority: 0.7,
      changefreq: 'weekly',
      exclude: ['/admin/*'],
    },
  },
} satisfies OneProjectOptions
```

| Option | Description |
| --- | --- |
| `renderer` | `'dom'` (default) renders to the browser DOM; `'canvas'` renders the app to a canvas from a [Stage](stage-and-skins.md) web worker. |
| `defaultRenderMode` | The mode of pages without a `+ssg`, `+ssr` or `+spa` suffix. |
| `deploy` | What `one build` writes: `'node'` (runs on Bun and Node), `'cloudflare'` (a Worker at `dist/server/server.mjs` with an `ASSETS` binding) or `'vercel'` (`.vercel/output`). |
| `inlineLayoutCSS` | Inline every stylesheet into the HTML, not only `*.inline.css` files. |
| `linkPrefetch` | Prefetch a linked route's code and loader data on hover, when the link scrolls into view, or when the pointer heads toward it (`'intent'`). |
| `skewProtection` | Recover when a client navigates after a new deployment has replaced the assets it loaded. `'proactive'` also checks for new versions. |
| `redirects` | Redirects the server applies before matching routes. |
| `sitemap` | `true`, or `SitemapOptions`, to write `sitemap.xml` at build time. |

### Hydration

`web.hydrate` controls when production SSG and SSR pages with an [HTML shell](routing-layouts.md#root-layout-and-html-shell) load their client JavaScript. A route or layout can [override the setting](routing-exports.md#hydrate).

| Mode | Behavior |
| --- | --- |
| `'load'` | Starts loading the client from the document head. |
| `'paint'` | Default. Starts loading the client once the document is parsed and its largest content has painted, or sooner if the visitor interacts. |
| `'intent'` | Waits for the first sign of input, such as pointer movement, a tap or a key press. |

## style

Name media queries for `style()` objects:

```ts fileName=one.config.ts
export default {
  style: {
    media: {
      sm: '(max-width: 800px)',
      md: '(max-width: 1020px)',
      lg: '(max-width: 1280px)',
    },
  },
} satisfies OneProjectOptions
```

## alias

Set path aliases per platform (`web`, `native`) or per compiler environment (`client`, `ssr`, `ios`, `android`, `macos`, `linux`, `windows`):

```ts fileName=one.config.ts
export default {
  alias: {
    web: { '@app': './src' },
    ios: { '@storage': './src/storage.ios.ts' },
  },
} satisfies OneProjectOptions
```

## setupFile

Run a module before app code. Pass one path for every environment, or a map keyed by `'client' | 'server' | 'native' | 'ios' | 'android' | 'macos' | 'linux' | 'windows'`:

```ts fileName=one.config.ts
export default {
  setupFile: {
    client: './src/setup.client.ts',
    server: './src/setup.server.ts',
    native: './src/setup.native.ts',
  },
} satisfies OneProjectOptions
```

## react

`react.compiler` sets where the React Compiler runs:

```ts fileName=one.config.ts
export default {
  react: {
    compiler: process.env.NODE_ENV === 'production',
  },
} satisfies OneProjectOptions
```

`compiler` accepts a boolean, `'web'`, `'native'`, a `RegExp`, a `(id, env) => boolean` predicate, or `{ web, native }`.

## native

Set `native: false` for a web-only project. Otherwise `native` holds native-only app settings, permissions and extensions; `native.app` takes its name from the `app` block, which it requires:

```ts fileName=one.config.ts
export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      notifications: { push: true, apsEnvironment: 'production' },
      imagePicker: { camera: 'Take photos for your notes.' },
      speech: {
        microphone: 'Record voice notes.',
        recognition: 'Transcribe your speech.',
      },
      updates: {
        runtimeVersion: '1.0.0',
      },
      ios: {
        bundleId: 'com.example.myapp',
        teamId: 'ABCDE12345',
        faceIdUsageDescription: 'Unlock saved items with Face ID.',
        associatedDomains: ['webcredentials:example.com'],
        diagnostics: true,
        shareExtension: {
          appGroup: 'group.com.example.myapp',
          displayName: 'Save to MyApp',
          principalClass: 'ShareController',
          sources: ['native/ShareController.swift'],
          accepts: { text: true, webURLs: 1 },
        },
      },
      android: {
        applicationId: 'com.example.myapp',
        googleServicesFile: './google-services.json',
        languageModel: true,
        playBillingPublicKey: process.env.PLAY_BILLING_KEY,
        googleMapsApiKey: process.env.GOOGLE_MAPS_API_KEY,
      },
    },
    androidModules: {
      sources: ['native/android/MyModule.kt'],
      dependencies: [],
    },
  },
} satisfies OneProjectOptions
```

- `native.app.splash`: the launch screen, `{ source, backgroundColor, width?, resizeMode?, backgroundImage?, dark? }`. `source` is the centered artwork (PNG or SVG) drawn `width` points wide; `resizeMode: 'cover'` fills the iOS launch screen with it instead. `backgroundImage` adds a full-bleed image under the artwork on iOS, and `dark` takes its own `backgroundColor`, `source` and `backgroundImage` for dark appearance. Android's system splash shows the centered artwork on the color, cut to a 192 dp circle. Hold it past the first frame with [`One.LaunchScreen`](native/launch-screen.md).
- `native.app.ios.teamId`: the Apple developer team that signs the app. It needs `bundleId` beside it.
- `native.css`: `true` by default. Set `false` to skip compiling app stylesheets for native targets.
- `native.reactNative`: `false` by default, which runs One's own native host. Set `true` for the React Native host while migrating a React Native iOS app; the [upgrade guide](./upgrade.md) lists which libraries work. The first native build with `true` downloads the React Native runtime; apps that leave it `false` never download it. Each One release builds one React Native version, and the build names it when the app carries another, so add that `react-native` version before building.
- `native.rootWrapper`: a module whose default export wraps the native root component.
- `native.public`: the `public/` files iOS, Android and macOS builds copy into the app, so a root path such as `<img src="/poster.png">` loads offline. Every file by default; `false` copies none, and an array of globs relative to `public/` (`['images/**', 'poster.png']`) copies only the files that match. A root path the app doesn't carry loads from `ONE_SERVER_URL`. `one check` and native `one build` warn when the copied files pass 25 MB or 500 files, or when one is over 1 MB.

## devtools

```ts fileName=one.config.ts
export default {
  devtools: {
    inspector: true,
    editor: 'cursor',
    seoPreview: true,
    plugins: ['./devtools/my-panel.ts'],
  },
} satisfies OneProjectOptions
```

`devtools: false` turns off the web overlay and Source Inspector. See [Dev Tools](dev-tools.md).

## server, ssr, and bun

```ts fileName=one.config.ts
export default {
  server: {
    host: '0.0.0.0',
    port: 8081,
  },
  ssr: {
    external: ['sharp'],
  },
  bun: {
    conditions: ['development'],
    plugins: [],
  },
} satisfies OneProjectOptions
```

`bun.plugins` adds resolvers and source transforms. A plugin that also runs in native builds must resolve synchronously and return source from `onLoad`; when a hook reads files outside the module graph, it returns their absolute paths as `watchFiles` or `watchDirectories`.

## build

```ts fileName=one.config.ts
export default {
  build: {
    concurrency: 4,
    workers: true,
    securityScan: {
      level: 'error',
      safePatterns: ['ONE_PUBLIC_'],
    },
  },
} satisfies OneProjectOptions
```

- `concurrency`: how many static pages render at once.
- `workers`: `false` renders static pages on the main thread.
- `securityScan`: scan client bundles for credentials: `'warn'` (the default), `'error'`, `false`, or `{ level, safePatterns }`. A finding that contains a `safePatterns` string, or matches one of its regular expressions, is not reported.

## environmentGuards

Importing `server-only`, `client-only`, `web-only` or `native-only` fails the build in the wrong environment, so server secrets and browser-only code stay in their bundles. If a dependency trips a guard, `environmentGuards: { disableGuards: ['client-only'] }` turns that guard off, and `{ disabled: true }` turns off all of them.

## nativeCompiler

Options for the native ahead-of-time compiler:

- `define`: compile-time constants (`Record<string, string>`).
- `iosNitroModules`: iOS Nitro module directories the app doesn't import as a package, or `{ path, debug?, swiftPackage? }`. Installed [Nitro packages](native-source.md#nitro-packages) the app imports link without it.
- `plugins`: native compiler transform plugins.
