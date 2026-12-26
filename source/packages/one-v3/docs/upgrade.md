---
title: "Upgrade from One v2"
description: "Migrate a One v2 (Vite, Metro, React Native) app to current One (Bun, one.config.ts, portable HTML/CSS, and one/ui)."
---

Work on a branch and keep the v2 build running while you check the same routes, loaders and native screens on the new build. Move the web build first, then each native target.

## 1. Install the One CLI

Install `one` as described in [Installation](installation.md). The binary carries the framework, so One needs no entry in `package.json`.

Keep v2's `one` package while you migrate. Package scripts run `node_modules/.bin/one`, which is still v2, so run the installed binary from your shell (`one dev`, `one build`, `one serve`) until you remove the v2 package.

## 2. Replace `vite.config.ts` with `one.config.ts`

Create `one.config.ts` in the project root, move the options object from `one({ ... })` in `vite.config.ts` into its default export, and delete `vite.config.ts`. Routes and loaders keep working, so `one build && one serve` serves the same pages. One reads routes from `routes/`; set `routesDirectory` to keep v2's `app/`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  routesDirectory: 'app',
  web: { defaultRenderMode: 'ssr' },
  alias: { web: { '@app': './src' } },
  app: { name: 'MyApp' },
  native: {
    app: {
      ios: { bundleId: 'com.example.myapp' },
      android: { applicationId: 'com.example.myapp' },
    },
  },
} satisfies OneProjectOptions
```

What else moves:

| Area | Where it moves in One |
| --- | --- |
| Aliases | Vite aliases move to `alias.web`, `alias.client`, `alias.ssr`, or a native target (`alias.ios`, `alias.android`, `alias.macos`, `alias.linux`). |
| CSS and Tailwind | PostCSS transforms stay in `postcss.config.mjs`. For Tailwind v4, use `@tailwindcss/postcss`. |
| Plugins | Resolve and load hooks move to `bun.plugins`. Resolve synchronously, return source from `onLoad`, and return absolute `watchFiles` or `watchDirectories` for external files. |
| Environment variables | Client variables use the `ONE_PUBLIC_` prefix. `VITE_` variables still reach the client so you can rename them later. Keep secrets unprefixed and server-only. |
| Build files | Delete `metro.config.cjs`, `babel.config.cjs`, and `react-native.config.cjs` once you have cut over. |

## 3. Adopt strict portable TypeScript and `one check`

The first `one check`, `one dev` or `one build` writes One's types to `.one/types/`. Point `tsconfig.json` at them. They turn on strict mode, One's JSX types and the universal environment types:

```json fileName=tsconfig.json
{
  "extends": "./.one/types/tsconfig/app.json"
}
```

Code that uses browser globals (`window`, `document`, `navigator`) goes in `*.web.ts` or `*.web.tsx` files. The app config leaves those out; to type-check them, add a `tsconfig.web.json` that extends `./.one/types/tsconfig/web.json` and includes them. Then run `one check` to find every non-portable import, JSX prop and CSS property, and `one check --fix` to apply the safe JSX attribute renames.

## 4. Replace React Native primitives with HTML, CSS, and `UI.*`

Keep routes, URLs, loaders and state as they are, and convert leaf components first:

| One v2 / React Native | One |
| --- | --- |
| `<View>`, `<Text>`, `<Pressable>` | Semantic HTML (`main`, `section`, `div`, `p`, `span`, `button`, `a`) |
| `StyleSheet.create` | CamelCase `style` (`One.CSSProperties`), `style()` atomic classes, CSS custom properties, `light-dark()` |
| `<FlatList>` / `FlashList` | `<UI.VirtualList>` |
| Custom modals, sheets and menus | `Dialog`, `Sheet`, `Popover`, `Menu`, `Select`, `Tabs`, and `Toast` from `one/ui` |
| `react-native-reanimated` | `useValue` with the `motion` prop, `UI.Presence` |
| `react-native-gesture-handler` | `useGesture` |
| `defineBackgroundComputation` / `useBackgroundComputation` | A top-level `export async function` with the `'use background'` directive |
| `@vxrn/mdx` / Vite MDX | `one/markdown` (`renderMarkdownFile`, `renderMarkdownBlock`) |
| `Database.open({ name, location })` | `new Database(path)` (Bun's SQLite API) |
| v2's built-in sync module (removed) | Any sync engine, or `one/database` for SQLite |

React Native's `<View>` defaults to `display: 'flex'` and `flexDirection: 'column'`; an HTML `<div>` defaults to `display: 'block'`. Set `display: 'flex'` wherever layout depends on it.

Move browser-only CSS such as `cursor: 'pointer'` out of shared styles into `*.web.css` or `*.web.tsx`.

## 5. Cut over native targets

One builds native apps on its own host by default (`native.reactNative: false`). While you migrate an iOS app, set `native.reactNative: true` so React Native views and converted HTML and one/ui screens can share one tree. The first native build with `true` downloads the React Native runtime, and each One release builds one React Native version: when the build names a different version than the app carries, add that `react-native` version first. React Native core, Nitro packages, React Navigation and `react-native-screens`, `react-native-gesture-handler`, `react-native-reanimated` and `react-native-safe-area-context` work: One runs its own implementation of those four libraries in place of their code. Other libraries with native code are not compiled yet. Android builds a React Native app, but React Navigation's native stack does not run there yet.

Move custom CocoaPods modules to Swift packages or direct `.swift` imports, and Android native modules to direct `.kt` imports (with an optional `one.android.json` for Maven or AAR dependencies) or a Nitro package. Guard any top-level `new NativeEventEmitter(NativeModules.MyPod)` so an optional pod that is not linked does not throw at startup. Once nothing imports React Native, remove `native.reactNative: true`.

## 6. Verify before shipping

1. Run `one check` and fix every portability and TypeScript diagnostic.
2. Run `one test`, then `one verify`, which builds for production and audits light and dark at 390px and 1024px for accessibility, layout overflow, overflow at 200% text size, and scroll frame time.
3. Check direct URL loads, `<Link>` navigation, loader hydration, and on each native target the permissions, safe areas and render highlights.
