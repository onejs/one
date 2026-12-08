---
title: "Common issues"
description: "Fix frequent One portability, TypeScript, CSS, hydration, worker, and native networking errors."
---

`one check` catches most of these before the app runs. Run it first when something fails to compile or behaves differently on native.

## Browser-only CSS properties flagged by one check

Shared styles may use only the CSS that both browsers and One's native engine support. `one check` flags browser-only properties such as `cursor: 'pointer'`.

Move pointer and hover rules into a `*.web.css` stylesheet or a `*.web.tsx` component.

## Browser globals fail typecheck

The app preset in `tsconfig.json` loads `one/env/universal` instead of the full browser DOM library, so shared code can only use what every target has.

Do not add `"dom"` to `tsconfig.json`. Instead:

- In shared code, use `One.*` services (`One.Clipboard`, `One.Storage`, `One.Linking`) and hooks such as `useWindowSize()`.
- Put browser code in `*.web.ts` or `*.web.tsx` files, type-checked by a `tsconfig.web.json` that extends `./.one/types/tsconfig/web.json`. See [TypeScript](typescript.md#web-only-code).

## React Native layout imports

One screens use semantic HTML (`main`, `section`, `div`, `p`, `span`, `button`, `input`) and CSS (`One.CSSProperties` or `style()`). Unlike React Native's `<View>`, a `<div>` is not `display: 'flex'` with `flexDirection: 'column'` by default, so set flex wherever a layout depends on it.

## Relative `fetch()` URLs on native

A relative path such as `fetch('/api/items')` works in the browser, which has a page origin, but fails on iOS, macOS, Android and Linux.

Prefix requests with `process.env.ONE_SERVER_URL`, or load the data in a route `loader`:

```ts
const base = process.env.ONE_SERVER_URL ?? ''
const response = await fetch(`${base}/api/items`)
```

`one dev` sets `ONE_SERVER_URL` for you. Set it yourself for production native builds.

## `'use background'` compiler errors

A `'use background'` function must have a shape the compiler can move to a worker:

- A top-level `export async function name(...)` declaration with the directive as its first statement: not an arrow function, function expression or generator.
- Parameters that are plain identifiers or a rest parameter (`...args`), with values `structuredClone` can copy.
- A body without `this`, JSX, dynamic `import()`, `import.meta`, or variables from the rest of the file. Pass inputs as parameters or import them from a module that can run in a worker.

## Hydration mismatches on web

If React reports a hydration mismatch on the root document:

- In the root `_layout.tsx`, set `lang` on `<html>` and put `<meta charSet="utf-8" />` in `<head>`.
- Do not read `window`, `Date.now()` or `Math.random()` during the first render. Read the viewport with `useWindowSize()`, or set browser-only state in an effect.

## Safe-area overlap on mobile

On iOS and Android, a header, toolbar or bottom bar at the screen edge sits behind the status bar or home indicator unless padded. Pad with `env(safe-area-inset-top)` and `env(safe-area-inset-bottom)`, or wrap the screen in `UI.SafeArea.View`.

## Route changes not picked up

`one dev` picks up added and renamed routes and rewrites `routes.d.ts`. After changing where routes come from, such as adding `routes.ts` or changing `routesDirectory`, restart `one dev`.
