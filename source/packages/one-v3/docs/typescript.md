---
title: "TypeScript"
description: "Type-check apps with a strict preset, and catch code that will not run on every target with one check."
---

`one create` writes a `tsconfig.json` that extends One's app preset. `one check`, `one dev`, `one build` and `one export` keep the preset in `.one/types/` current, and write the same `tsconfig.json` when an app has none.

```json fileName=tsconfig.json
{
  "extends": "./.one/types/tsconfig/app.json"
}
```

The preset turns on strict mode, compiles JSX through `one/jsx-runtime`, and loads `one/env/universal`: the framework's environment declarations and the DOM globals every target supports. `one/jsx` supplies the element and prop types. Type a shared style object as `One.CSSProperties`.

An app that installs One from npm can extend `one/tsconfig/app` instead.

## Web-only code

Put browser-only code in `*.web.ts` or `*.web.tsx`, with a shared or native version of any module shared code imports. The app preset leaves out web variants and `+html.tsx`. To type-check them with the full browser libraries and React DOM's JSX types, add a `tsconfig.web.json` that extends `./.one/types/tsconfig/web.json` and includes those files and their entry points. A JSX pragma changes the JSX runtime for one file, but TypeScript libraries apply to the whole project.

## one check

Run `one check` at the app root before building. It checks HTML elements, JSX props, CSS, DOM APIs and platform imports against what each target supports, then runs TypeScript, including `tsconfig.web.json` when it exists.

| Command | Use |
| --- | --- |
| `one check` | Check shared and platform code and run TypeScript. |
| `one check --target ios` | Check the source as the iOS target sees it, then typecheck the app project. Targets: `all` (default), `shared`, `web`, `native`, `ios`, `android`, `macos`, `linux`, `windows`. |
| `one check --format json` | Print `{ errors, fixed, diagnostics }`. Each diagnostic has a rule code, severity, file, line, column and message. |
| `one check --fix` | Apply unambiguous JSX attribute renames, then check the result. |
| `one check --no-types` | Run the source checks without TypeScript. |
| `one check --react-compiler warn` | Also report React Compiler diagnostics, as warnings or (`error`) errors. |

In shared code, branch on `process.env.ONE_PLATFORM` for a small build-time difference and use a platform file for a larger one. Keep server-only modules out of client and native imports.
