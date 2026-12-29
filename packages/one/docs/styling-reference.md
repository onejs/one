---
title: "Styling reference"
description: "Every CSS property, value and selector One supports on native, what differs by platform, and what the native engine ignores."
---

One styles HTML elements with standard CSS on every target. On the web the browser applies it. On iOS, Android, macOS, Linux, and Windows, One's native engine applies the same CSS, and the property, keyword and selector lists below come from that engine's source.

## Rules that prevent most mistakes

- Run `one check`. It reports properties, selectors and at-rules the native engine lacks, keywords native drops, and React Native names in shared code. It skips values that use `var()` or `env()`.
- A `<div>` is `display: block`. Set `display: 'flex'` to get a flex container, and expect CSS defaults (`flex-direction: row`), not React Native's.
- Keyword properties accept only the keywords listed under [Properties](#properties). Native drops any other value, even valid CSS: `textTransform: 'full-width'` works in a browser and is ignored on a phone.
- Write CSS property names. React Native spellings such as `paddingHorizontal`, `marginStart` and `shadowOffset` work on native and disappear on the web, and `one check` reports them in shared files. Use `paddingInline`, `marginInlineStart` and `boxShadow`.
- Phones have no hover. iOS and Android report `hover: none` and a coarse pointer, so the `hover` condition in `style()` and `@media (hover: hover)` never apply there. Desktop native targets (macOS and Linux) support `hover` and standard CSS `cursor` values.
- A bare number becomes `px`, except for React's unitless properties (`opacity`, `flex`, `zIndex`, `fontWeight`, `lineHeight` and a few more). In a browser `lineHeight: 20` means twenty times the font size, so give line heights a unit.
- Theme with custom properties, `color-scheme: light dark` and `light-dark()`. They work the same everywhere.
- `dvh`, `svh` and `lvh` all equal `vh` on native. Use `env(safe-area-inset-*)` to keep content clear of the notch and home indicator.
- On iOS, `px` font sizes follow the user's text size setting. Set `text-size-adjust: none` on text that must not grow.

## Writing styles

Use inline `style` for one-off declarations and `style()` from `one` for reusable atomic classes. Spread a piece onto an element with `{...style(base, override)}`. A later piece wins when it sets the same property under the same condition. Plain `.css` files and Tailwind v4 also work on native (see [CSS loading and Tailwind v4](guides-css.md)).

A `style()` value can be conditional, as an object (`{ default: 12, md: 24, hover: 'red' }`) or a string (`'12px md:24px'`). Join up to three conditions with colons (`'hover:dark:red'`). Names you add under `style.media` in `one.config.ts` become conditions too. There is no macOS or Linux condition, so use platform files (`Card.macos.tsx`) for those.

## Conditions in style()

`hover` `focus-within` `focus` `focus-visible` `active` `disabled` `web` `ios` `android` `starting` `dark` `light` `reduced-motion`

## Platform differences

Every native target runs the same engine. The differences come from what each platform reports to it.

| | iOS | Android | macOS | Linux, Windows |
| --- | --- | --- | --- | --- |
| `hover`, fine pointer | no | no | yes | yes |
| `px` font sizes follow text size | yes | no | no | no |
| `-apple-system-*` fonts and colors | yes | dropped | yes | dropped |
| `system-ui` font | SF Pro | Roboto | SF Pro | GTK font, Segoe UI |
| `env(safe-area-inset-*)` | device insets | device insets | window insets | 0 |
| `env(keyboard-inset-*)` | yes | yes | 0 | 0 |
| `prefers-reduced-motion`, `prefers-contrast: more` | yes | yes | yes | never match |
| Default `:focus-visible` ring | none | none | yes | yes |
| `app-region: drag` | ignored | ignored | yes | Linux only |

Keyboard insets are 0 until the app runs `if (navigator.virtualKeyboard) navigator.virtualKeyboard.overlaysContent = true`. Firefox and Safari have no `virtualKeyboard`. The web column is whatever the browser supports, which includes everything here.

On the web, One writes CSS for Chrome and Edge 111, Firefox 114, Safari 16.4 and later, the browsers released since March 2023. It keeps syntax those browsers support, such as `inset`, media ranges and `oklch()`, and adds no fallbacks for older ones.

## Values

| Category | Supported values and notes |
| --- | --- |
| Lengths | `px` `%` `em` `rem` `ch` `ex` `lh` `rlh` `vw` `vh` `vmin` `vmax` `vi` `vb` `cqw` `cqh` `cqi` `cqb` `cqmin` `cqmax` `in` `cm` `mm` `q` `pt` `pc`. `dv`, `sv`, and `lv` equal plain viewport units; `vi`/`vb` equal `vw`/`vh`. Unsupported: `ic`, `cap`, `rex`, `rch`. |
| Angles | `deg` `grad` `rad` `turn`. |
| Math and anchors | `calc()` (including unitless division), `min()`, `max()`, `clamp()`, `round()`, `mod()`, `rem()`, `abs()`, `sign()`, `sin()`, `cos()`, `tan()`, `asin()`, `acos()`, `atan()`, `atan2()`, `pow()`, `sqrt()`, `hypot()`, `log()`, `exp()`, with `pi`, `e`, and `infinity`, plus `anchor()` and `anchor-size()`. |
| Colors | Hex, named colors, `currentcolor`, `rgb()`, `hsl()`, `hwb()`, `lab()`, `lch()`, `oklab()`, `oklch()`, `light-dark()`, and `color()` in `srgb`, `srgb-linear`, or `display-p3` (drawn in sRGB, with `none` components). `color-mix()` supports every CSS color space and hue method, and every color function supports relative syntax such as `rgb(from var(--brand) r g b / 50%)`. |
| Gradients | `linear-gradient()`, `radial-gradient()`, `conic-gradient()`, and their `repeating-` forms, interpolated in `srgb`, `oklab`, `oklch`, or `hsl`. |
| Filters | Every standard filter function, plus `url()` with a quoted URL. |
| Transforms | Every 2D and 3D transform function. |
| Scroll animations | On `scroll()`, use `animation-range` with a start and optional end, or set each end separately. Use `normal`, lengths, percentages or `calc()`. For example, `animation-range: 0 64px` finishes at 64 pixels. Declare the range after `animation`, which resets it. Named ranges and ranges on `view()` are unsupported. |
| Font smoothing | On macOS, `-webkit-font-smoothing` affects text drawn by One, including nested spans. `auto` keeps Apple’s default. `antialiased` draws lighter text. System controls keep their own rendering. |
| `env()` | `safe-area-inset-*` and `keyboard-inset-*`. |
| Media features | `width` `height` `aspect-ratio` `orientation` `resolution` `prefers-color-scheme` `prefers-reduced-motion` `prefers-contrast` `hover` `pointer` `any-hover` `any-pointer`. Media lengths accept `px`, `em`, `rem`, and physical units (not viewport units). `print` never matches. |
| At-rules | `@layer`, `@media`, `@container` (size and `style()` queries), `@supports` (including `selector()`), `@starting-style`, `@property`, `@keyframes`, and `@font-face`. Nested rules inside a style rule can be `@media`, `@container`, `@supports`, or `@starting-style`. |
| `@font-face` | Reads only `font-family` and a base64 `data:` URL in `src`. Load other fonts through the app's font setup. |
| Ignored at-rules | Native ignores `@scope`, `@page`, `@namespace`, `@counter-style`, `@position-try`, and `@view-transition`, and `one check` reports them in shared CSS. The build inlines `@import`. |
| Native fallbacks | Draws `font-style: oblique` as `italic`, `border-style: groove \| ridge \| inset \| outset` as shaded solid borders, and `visibility: collapse` as `hidden`. |

## Properties

`-*` stands for all ten side forms: `-top`, `-right`, `-bottom`, `-left`, `-block`, `-inline`, and each with `-start` and `-end`. A property followed by values accepts only those keywords on native.

### Layout

`aspect-ratio` `bottom` `contain` `container` `container-name` `inset` `inset-block` `inset-block-end` `inset-block-start` `inset-inline` `inset-inline-end` `inset-inline-start` `left` `overflow-clip-margin` `right` `top` `z-index`

- `box-sizing`: border-box, content-box
- `clear`: none, left, right, both, inline-start, inline-end
- `container-type`: normal, inline-size, size, scroll-state
- `content-visibility`: visible, hidden, auto
- `display`: flex, none, contents, block, flow-root, inline, inline-block, grid, inline-grid, inline-flex, table, inline-table, table-row-group, table-header-group, table-footer-group, table-row, table-column-group, table-column, table-cell, table-caption, list-item, -webkit-box, -webkit-inline-box
- `float`: none, left, right, inline-start, inline-end
- `isolation`: auto, isolate
- `overflow`, `overflow-x`, `overflow-y`: visible, hidden, scroll, clip, auto
- `overflow-wrap`: normal, break-word, anywhere
- `position`: relative, absolute, static, fixed, sticky
- `visibility`: visible, hidden, collapse

### Flex and grid

`column-gap` `flex` `flex-basis` `flex-flow` `flex-grow` `flex-shrink` `gap` `grid` `grid-area` `grid-auto-columns` `grid-auto-flow` `grid-auto-rows` `grid-column` `grid-column-end` `grid-column-gap` `grid-column-start` `grid-gap` `grid-row` `grid-row-end` `grid-row-gap` `grid-row-start` `grid-template` `grid-template-areas` `grid-template-columns` `grid-template-rows` `justify-items` `justify-self` `order` `place-content` `place-items` `place-self` `row-gap`

- `align-content`: flex-start, flex-end, center, stretch, space-between, space-around, space-evenly, start, end, normal
- `align-items`: flex-start, flex-end, center, stretch, baseline, last baseline, self-start, self-end, start, end, normal, first baseline
- `align-self`: auto, flex-start, flex-end, center, stretch, baseline, last baseline, self-start, self-end, start, end, first baseline
- `flex-direction`: row, column, row-reverse, column-reverse
- `flex-wrap`: nowrap, wrap, wrap-reverse
- `justify-content`: flex-start, flex-end, center, space-between, space-around, space-evenly, left, right, start, end, normal, stretch

### Size and spacing

`block-size` `height` `inline-size` `margin` `margin-*` `max-block-size` `max-inline-size` `max-height` `max-width` `min-block-size` `min-inline-size` `min-height` `min-width` `padding` `padding-*` `width`

### Color and background

`accent-color` `background` `background-attachment` `background-blend-mode` `background-clip` `background-color` `background-image` `background-origin` `background-position` `background-position-x` `background-position-y` `background-repeat` `background-size` `caret-color` `color` `color-scheme` `object-position` `opacity`

- `image-rendering`: auto, pixelated, crisp-edges
- `mix-blend-mode`: normal, plus-lighter, plus-darker, multiply, screen, overlay, darken, lighten, color-dodge, color-burn, hard-light, soft-light, difference, exclusion, hue, saturation, color, luminosity, destination-out
- `object-fit`: contain, cover, fill, scale-down, none

### Borders and corners

`border` `border-*` `border-*-color` `border-*-style` `border-*-width` `border-bottom-left-radius` `border-bottom-right-radius` `border-top-left-radius` `border-top-right-radius` `border-color` `border-end-end-radius` `border-end-start-radius` `border-image` `border-radius` `border-start-end-radius` `border-start-start-radius` `border-width` `corner-shape` `outline` `outline-color` `outline-offset` `outline-width`

- `border-style`, `outline-style`: none, hidden, solid, dashed, dotted, double, groove, ridge, inset, outset

### Shadows, filters, clips and masks

`-webkit-box-shadow` `backdrop-filter` `box-shadow` `clip` `clip-path` `clip-rule` `filter` `mask` `mask-clip` `mask-composite` `mask-image` `mask-mode` `mask-origin` `mask-position` `mask-repeat` `mask-size` `mask-type` `text-shadow`

### Text

`-webkit-background-clip` `-webkit-box-orient` `-webkit-line-clamp` `-webkit-text-fill-color` `font` `font-family` `font-size` `font-variant` `font-variant-caps` `font-variant-numeric` `font-variation-settings` `font-weight` `initial-letter` `letter-spacing` `line-clamp` `line-height` `text-decoration` `text-decoration-color` `text-decoration-thickness` `text-indent` `text-size-adjust` `text-underline-offset` `text-wrap` `text-wrap-mode` `vertical-align` `word-spacing`

- `-webkit-font-smoothing`: auto, none, antialiased, subpixel-antialiased
- `direction`: inherit, ltr, rtl
- `font-style`: normal, italic, oblique
- `hyphens`: manual, none
- `text-align`: left, center, right, justify, start, end, auto
- `text-align-last`: auto, start, end, left, right, center, justify
- `text-decoration-line`: none, underline, line-through, underline line-through, line-through underline
- `text-decoration-style`: solid, double, dotted, dashed
- `text-overflow`: clip, ellipsis
- `text-transform`: none, uppercase, lowercase, capitalize
- `text-wrap-style`: auto, balance, pretty
- `user-select`: auto, none, text, all
- `white-space`: normal, pre, nowrap, pre-wrap, pre-line, break-spaces, preserve-breaks nowrap, break-spaces nowrap

### Motion

`animation` `animation-delay` `animation-direction` `animation-duration` `animation-fill-mode` `animation-iteration-count` `animation-name` `animation-play-state` `animation-range` `animation-range-end` `animation-range-start` `animation-timeline` `animation-timing-function` `perspective` `perspective-origin` `rotate` `scale` `transform` `transform-origin` `transition` `transition-behavior` `transition-delay` `transition-duration` `transition-property` `transition-timing-function` `translate` `view-transition-name`

- `backface-visibility`: visible, hidden
- `transform-box`: content-box, border-box, fill-box, stroke-box, view-box
- `transform-style`: flat, preserve-3d

### Scroll and touch

`field-sizing` `overflow-anchor` `overscroll-behavior` `overscroll-behavior-x` `overscroll-behavior-y` `scroll-margin` `scroll-margin-*` `scroll-padding` `scroll-padding-*` `scroll-snap-align` `scroll-snap-stop` `scroll-snap-type` `scrollbar-width` `touch-action`

- `app-region`: none, drag, no-drag
- `pointer-events`: auto, none, box-none, box-only

### Anchors

`anchor-name` `position-anchor` `position-area` `position-try` `position-try-fallbacks`

### Lists, tables and generated content

`border-spacing` `content` `counter-increment` `counter-reset` `counter-set` `list-style` `shape-margin` `shape-outside`

- `border-collapse`: separate, collapse
- `caption-side`: top, bottom
- `list-style-position`: outside, inside
- `list-style-type`: disc, none, decimal, circle, square, lower-alpha, upper-alpha, lower-roman, upper-roman
- `table-layout`: auto, fixed

### SVG

`fill` `fill-opacity` `fill-rule` `r` `rx` `ry` `stop-color` `stop-opacity` `stroke` `stroke-dasharray` `stroke-dashoffset` `stroke-linecap` `stroke-linejoin` `stroke-miterlimit` `stroke-opacity` `stroke-width`

### Other

`-peach-allow-font-scaling` `-webkit-appearance` `all` `will-change` `word-wrap`

- `appearance`: auto, none
- `cursor`: auto, default, none, context-menu, help, pointer, progress, wait, cell, crosshair, text, vertical-text, alias, copy, move, no-drop, not-allowed, grab, grabbing, e-resize, n-resize, ne-resize, nw-resize, s-resize, se-resize, sw-resize, w-resize, ew-resize, ns-resize, nesw-resize, nwse-resize, col-resize, row-resize, all-scroll, zoom-in, zoom-out
- `word-break`: normal, break-all, keep-all

## Selectors

Pseudo-classes: `:active` `:any-link` `:checked` `:disabled` `:empty` `:enabled` `:first-child` `:first-of-type` `:focus` `:focus-visible` `:focus-within` `:has` `:hover` `:indeterminate` `:is` `:lang` `:last-child` `:last-of-type` `:link` `:modal` `:not` `:nth-child` `:nth-last-child` `:nth-last-of-type` `:nth-of-type` `:only-child` `:only-of-type` `:open` `:optional` `:placeholder-shown` `:popover-open` `:read-only` `:read-write` `:required` `:root` `:scope` `:where`

Pseudo-elements: `::after` `::before` `::first-letter` `::marker` `::placeholder` `::selection`

Combinators: descendant (space), `>`, `+`, `~`, and nesting with `&`.

## Not on native

Common properties the native engine does not read. `one check` reports them in shared code, so keep them in `*.web.css` or `*.web.tsx`.

`font-feature-settings` `font-stretch` `font-kerning` `tab-size` `writing-mode` `scroll-behavior` `scrollbar-color` `scrollbar-gutter` `resize` `zoom` `columns` `column-count` `quotes` `text-rendering` `text-underline-position` `text-decoration-skip-ink` `white-space-collapse` `border-image-source` `offset-path` `paint-order` `scroll-timeline` `view-timeline` `interpolate-size`

## Native-only names

React Native spellings the native engine also reads. Browsers drop them and `one check` reports them in shared files, so write the CSS name instead (`paddingInline`, not `paddingHorizontal`).

`end` `fr` `include-font-padding` `margin-end` `margin-horizontal` `margin-start` `margin-vertical` `padding-end` `padding-horizontal` `padding-start` `padding-vertical` `shadow-offset` `start` `text-shadow-offset`
