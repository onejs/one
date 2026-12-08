---
title: "CSS: The Good Parts"
description: "How One's native CSS engine compiles stylesheets at build time, which CSS features work identically across web and native, and what is intentionally left out."
---

One runs standard CSS on iOS, macOS, Android and Linux without a browser engine. It implements the parts of modern CSS that apps use in C++, leaves out legacy document features, and checks every shared rule with `one check` while you write it.

## How CSS runs natively

A native build never parses CSS text at runtime or passes styles through JavaScript objects on render:

1. **Compiled at build time (`.pcss`).** The Bun build turns stylesheets into a binary table of interned strings, integer property IDs and precompiled selectors.
2. **Indexed matching in C++.** Rules are bucketed by `#id`, `.class`, tag, attribute and state, so restyling an element checks only its buckets, not the whole stylesheet.
3. **No bridge per frame.** Computed styles go straight to the native layout engine (block, inline, Flexbox and Grid), to platform views, and to GPU-composited filters, clips, shadows and animations.

## Two ways to author styles

### 1. Compiled `style()` atomic classes

Use `style()` from `one` for component styles. Each declaration compiles to an atomic class at build time, so there is no specificity to fight, nothing leaks through the cascade, and nothing runs at render.

```tsx fileName=components/Badge.tsx
import { style } from 'one'

const base = style({
  display: 'inline-flex',
  alignItems: 'center',
  gap: 6,
  paddingBlock: 4,
  paddingInline: 10,
  borderRadius: 999,
  backgroundColor: 'light-dark(#f2f2f5, #1c1c1e)',
  color: 'light-dark(#1d1d1f, #f5f5f7)',
})

const highlight = style({
  backgroundColor: '#eab308',
  color: '#141208',
})

export function Badge({ active, label }: { active?: boolean; label: string }) {
  return <span {...style(base, active && highlight)}>{label}</span>
}
```

In `style(base, override)`, later arguments win, with no `!important` and no specificity.

### 2. Standard `.css` files and Tailwind v4

Imported `.css` files and Tailwind v4 (`@tailwindcss/postcss`) work on web and native with no setup (`native.css` is on by default). The native engine supports `@layer`, specificity, combinators, nesting, custom properties, and media and container queries, so existing stylesheets and Tailwind v4 utilities run natively with high fidelity (200/224 WPT app CSS cases matched natively beside Chromium's 202/224, and 97.87% Tailwind v4 utility coverage: 22,201 of the 22,685 named Tailwind v4.2.2 default utilities match Chromium on the Linux native core, 2026-11-19).

## What is in "The Good Parts"

The [styling reference](styling-reference.md) lists every property, keyword, selector and value form the native engine supports, what differs by platform, and what it drops.

### Block and inline layout, not only Flexbox

One lays out CSS block and inline flow natively (`display: block`, `inline`, `inline-block`, `flow-root`, `contents`, `list-item` and `table`) as well as `flex`, `inline-flex`, `grid` and `inline-grid`. Paragraphs, headings, inline `<span>` badges, `<code>` chips and links wrap across lines on every native platform, with no rule that text must sit in a `<Text>`.

### App defaults

| Default | Behavior |
| --- | --- |
| Text selection | Interactive `one/ui` controls (buttons, checkboxes, switches, sliders, tab triggers, menu items) default to `user-select: none` so long presses feel native. Prose, links, code, and inputs stay selectable. |
| Dynamic Type | On iOS, CSS font sizes follow the user's Dynamic Type setting. Set `text-size-adjust: none` to opt out. |
| Block, not flex | A `<div>` defaults to `display: block`, unlike React Native's `<View>`. Set `display: 'flex'` for a flex container. |

## What is intentionally left out

To keep the native engine small and predictable, One leaves out browser-only layout and rendering hints such as `will-change`, `resize`, `columns`, `writing-mode`, print layout, and document-only CSS. The styling reference lists exactly what native does not read. Browser-only rules and DOM globals belong in `*.web.css` and `*.web.ts(x)` files.

## Enforced at edit time with `one check`

`one check` validates the property names and selectors in every inline `style`, `style()` call, and imported `.css` file against the capability manifest generated from the native engine. It does not yet check keyword values or at-rules, so read the [styling reference](styling-reference.md) for those:

```bash
one check
one check --target ios
```

If a shared file uses `will-change: transform`, `columns`, or an unsupported selector, `one check` reports the line and suggests a `*.web.css` file or a portable alternative.

## Related

- [How the runtime works](runtime.md)
- [Styling reference](styling-reference.md)
- [Styling, reactive values, and gestures](styling.md)
- [CSS loading and Tailwind v4](guides-css.md)
- [TypeScript and one check](typescript.md)
