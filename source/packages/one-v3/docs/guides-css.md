---
title: "CSS loading and Tailwind v4"
description: "Optimize CSS delivery with compiled style(), layout CSS ordering, .inline.css, native.css, and Tailwind v4."
---

One compiles `style()` classes and CSS files with Bun, loads layout styles before scripts on the web, and runs the portable CSS subset in its native C++ engine. The [styling reference](styling-reference.md) lists every property, keyword and selector native supports.

## Compiled `style()` atomic classes

`style()` from `one` compiles reusable atomic styles at build time, with no CSS-in-JS runtime. Name media queries under `style.media` in `one.config.ts`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  style: {
    media: {
      sm: '(max-width: 800px)',
      md: '(max-width: 1020px)',
    },
  },
} satisfies OneProjectOptions
```

```tsx fileName=components/Card.tsx
import { style } from 'one'

const card = style({
  padding: 16,
  borderRadius: 12,
  backgroundColor: 'var(--surface)',
})

export function Card({ title }: { title: string }) {
  return <section {...card}>{title}</section>
}
```

Keep shared styles to the portable subset `one check` enforces. Put browser-only rules such as `cursor: pointer` or `:hover` effects in `*.web.css` or `*.web.tsx`.

## CSS loading order and `.inline.css`

In production web builds:

- **Layout CSS**, imported by a `_layout.tsx`, loads before JavaScript, so the page never shows unstyled.
- **Page CSS**, imported by a route, loads with that route.
- **`.inline.css` files** are inlined as `<style>` tags in `<head>`, for critical styles that must not wait for a request:

```tsx fileName=routes/_layout.tsx
import './critical.inline.css'
import './app.css'
```

`web.inlineLayoutCSS: true` inlines every stylesheet, not only `.inline.css` files.

## CSS stylesheets on native

Native builds compile stylesheets by default (`native.css: true`). `one check --target native` checks that shared stylesheets stay inside what native supports. Set `native.css: false` to turn native stylesheets off.

## Using Tailwind v4

Add `postcss`, `tailwindcss` and `@tailwindcss/postcss` to the app's dependencies, and a `postcss.config.mjs`:

```js fileName=postcss.config.mjs
export default {
  plugins: {
    '@tailwindcss/postcss': {},
  },
}
```

Put `@import "tailwindcss";` in a stylesheet. `one dev` and `one build` run PostCSS on it. `one dev` keeps one PostCSS process running so saves show quickly, and a class you stop using stays in the page until you save a stylesheet. `one check` accepts Tailwind's directives, such as `@theme` and `@custom-variant`, since PostCSS compiles them away. It checks your own CSS, not the utility CSS Tailwind generates.
