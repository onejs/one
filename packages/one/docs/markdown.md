---
title: "Markdown with components"
description: "Render static Markdown files with server JSX components in loaders, or stream interactive component blocks in AI replies."
---

`one/markdown` renders Markdown that contains components, from a file or from a streamed reply. A component tag sits on its own line and names a component from the map the app allows, starting with a capital letter. Props take quoted strings, bare boolean flags and JSON values in braces. A paired tag wraps Markdown children.

<DocExample name="field-notes" />

```markdown
## Results

<ResultCard title="Recent runs" values={[12, 18, 21]} compact />

<ResultCard title="Details">

The sample covers **three runs**.

</ResultCard>
```

The server rejects unknown components and invalid props. JSON in braces needs double-quoted keys. The app supplies every component.

## Render a file in a loader

Called in a `loader`, `renderMarkdownFile` reads the file, parses its frontmatter, collects headings for a table of contents, highlights code blocks, and returns the rendered tree as data. `useLoader` revives it on web and native, so no Markdown parser ships to the client.

```tsx fileName=routes/report+ssg.tsx
import { useLoader } from 'one'
import { renderMarkdownFile } from 'one/markdown'
import { ResultCard } from '../ui/ResultCard'

export function loader() {
  return renderMarkdownFile('content/report.md', { components: { ResultCard } })
}

export default function Report() {
  const { content, headings } = useLoader(loader)
  return (
    <main>
      <nav aria-label="On this page">
        {headings.map(({ id, title }) => (
          <a key={id} href={`#${id}`}>
            {title}
          </a>
        ))}
      </nav>
      {content}
    </main>
  )
}
```

```tsx fileName=ui/ResultCard.tsx
import type { ReactNode } from 'react'

export function ResultCard({
  title,
  values,
  children,
}: {
  title: string
  values?: number[]
  compact?: boolean
  children?: ReactNode
}) {
  return (
    <section>
      <strong>{title}</strong>
      {values?.join(', ')}
      {children}
    </section>
  )
}
```

Pass `renderCode` to render some fenced languages, such as diagrams, as your own JSX; return `undefined` to keep the highlighted block. One’s built-in scanner highlights fenced code on the server, in browsers and in native apps. See [Code and diff](ui-code.md) for standalone code blocks and diffs.

A plain component runs only on the server and ships no JavaScript. Put `'use client'` at the top of a component file when it needs state or event handlers; the client then loads only the `'use client'` modules the document uses.

## Render blocks in a streamed reply

For a streamed reply, pass `source`, `streaming` and `renderBlock` to `Markdown` from `one/markdown`. When a whole component block has arrived, `renderBlock` gets its source while the rest of the reply keeps rendering. Keep `renderBlock` stable between updates so an unchanged block reuses its output.

Back `renderBlock` with a `+api.ts` endpoint that calls `renderMarkdownBlock`:

```ts fileName=routes/api/report-block+api.ts
import { renderMarkdownBlock } from 'one/markdown'
import { ResultCard } from '../../ui/ResultCard'

export async function POST(request: Request) {
  const source = await request.text()
  if (source.length > 4096) return new Response(null, { status: 413 })
  return Response.json(await renderMarkdownBlock(source, { components: { ResultCard } }))
}
```

If a streamed block renders a `'use client'` component, also import that module in the route that shows the reply, so the client can hydrate it. Check request size and access in the endpoint as in any API route.

## Highlight search results

```tsx
import { Markdown } from 'one/markdown'

<Markdown
  source="Find **red** apples and [red apples](/fruit)."
  search={{ query: 'red apples', activeIndex: 1 }}
/>
```

Both occurrences are highlighted. The second is active and remains a link.
`activeIndex` counts non-overlapping matches from zero in document order.
Omit it or pass an out-of-range index to leave all matches inactive.
An empty query or omitted `search` restores ordinary rendering.
Style the spans with `.one-md-match` and `.one-md-match.one-md-active`.

Search compares literal, case-sensitive text after Markdown parsing and entity
decoding, before CSS whitespace collapsing. It includes code and link labels,
skips destinations, image metadata and custom component output, and can span
inline formatting. Blocks, table cells, images and hard breaks separate matches.
The index counts occurrences, never Markdown source offsets. Matching uses
well-formed UTF-16 without normalization. For example, precomposed é and an e
followed by a combining accent differ. A query can match part of a grapheme.

While searching, web and native (including macOS) use the shared JSX parser
and rescan text on updates, including streaming updates. For large documents
this costs more than incremental rendering. Code appears without syntax colors.
Native formatting may differ, and native image galleries and Markdown-specific
font scaling are bypassed. Text selection follows `userSelect`, but changing
the query or switching renderers may reset a selection. Moving the active index
only changes highlight classes for unchanged text. Search does not scroll or
change the selection to the active result. This prop applies to the live
`Markdown` component, not previously rendered loader output.

## Style Markdown with CSS

`Markdown` renders the same elements on web and native, so one stylesheet styles it everywhere. Pass `className` and write ordinary rules under it:

```tsx fileName=ui/Reply.tsx
import './reply.css'
import { Markdown } from 'one/markdown'

export function Reply({ text }: { text: string }) {
  return <Markdown source={text} className="reply" />
}
```

```css fileName=ui/reply.css
.reply .one-markdown-text > :is(p, ul, ol, pre, .one-markdown-table) {
  margin-bottom: 12px;
}
.reply h2 {
  font-size: 21px;
}
.reply pre {
  background: var(--code-background);
}
.reply code:not(pre code) {
  font-size: 0.9em;
}
.reply th {
  font-weight: 600;
}
```

The document renders this tree:

```
div.one-markdown.<className>
  div.one-markdown-text            each stretch of text between rendered blocks
    p, h1–h6, hr
    blockquote > p
    ul, ol > li > p, ul, ol        a task item starts with input[type=checkbox]
    pre > code.language-<lang> > span.one-md-tok-<scope>
    div.one-markdown-table > table > thead, tbody > tr > th, td
    div.one-markdown-images > .one-markdown-image > img
    inline: a, strong, em, del, code, .one-markdown-image > img
```

One’s defaults live in a stylesheet whose selectors use `:where()`, so any rule under your class overrides them. Markdown takes its font and color from its container, and the defaults use `light-dark()`, so they follow the color scheme. Every property in the [styling reference](styling-reference.md) works on native.

## Describing components to a model

When a model writes the Markdown, tell it each allowed component's name and purpose, each prop's type, whether it takes Markdown children, and one example:

> Use `ResultCard` to summarize a set of runs. Supply a `title` string, an optional `values` array of numbers, and an optional `compact` boolean. Put each tag on its own line. Example: `<ResultCard title="Recent runs" values={[12, 18, 21]} compact />`.
