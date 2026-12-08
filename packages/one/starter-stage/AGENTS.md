# One Stage app

This app is built with One and drawn on a Stage: a canvas on a web page, run by One's own layout, CSS, input and painting engine in a worker (`web.renderer: 'canvas'` in `one.config.ts`). The page mirrors the app's accessibility tree into the DOM, and text fields use the browser's editing.

## Read the docs in this project

One's documentation is in `.one/docs/`. Read `.one/docs/stage-and-skins.md` first, then `.one/docs/app-model.md`. `one mcp` gives a coding agent the same docs with search, plus `one check` and `one verify`. One 3 is not One 2, Vite, Metro or React Native, so look an API up before you use it.

## Write HTML and CSS

- Build screens from HTML elements, styled with camelCase inline styles typed as `One.CSSProperties`, CSS files, or `style()` classes from `one`. CSS variables and `light-dark()` work.
- Never import React Native components (`View`, `Text`, `Pressable`, `FlatList`, `StyleSheet`).
- The app runs in a worker, so it has no `window` or `document`. Use `UI.*` controls and `One.*` services instead of browser APIs.
- Keep `tsconfig.json` on One's app preset.
- Move heavy work off the UI thread by starting a top-level `export async function` with `'use background'`.

## Check every change

1. `one check` reports JSX, CSS, import and type errors.
2. `one test --runtime .one/stage` runs the `*.one.test.ts` files against the Stage runtime.
3. `one verify` builds the production web app, runs the tests, and audits accessibility, overflow and scrolling.

`one dev` runs the app with hot reload.
