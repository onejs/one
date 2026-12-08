---
title: "Code and Diff"
description: "Cross-platform syntax-highlighted code blocks, split and stacked diffs with intraline highlights, and low-level tokenization helpers."
---

One has built-in syntax highlighting and diff views on web, iOS, macOS, Android, Linux and Windows. Code, Diff and Markdown share One’s scanner across server rendering, browsers and native apps. The scanner supports 31 language grammars and processes streamed code incrementally.

<DocExample name="code-diff" />

## Code blocks

`Code` from `one/ui` renders a framed, highlighted code block. Pass `code`, plus `language` or a `fileName` to infer the language from.

Use `theme` to set token colors and `style` to style the frame. On the web, theme colors can reference CSS custom properties.

```tsx fileName=components/Snippet.tsx
import * as UI from 'one/ui'

const source = `export async function loader({ params }: { params: { id: string } }) {
  return { item: await getItem(params.id) }
}`

export function Snippet() {
  return (
    <UI.Code
      code={source}
      fileName="routes/items/[id]+ssr.tsx"
      theme="auto"
      showLineNumbers
      highlightLines={[2]}
    />
  )
}
```

### `UI.Code` props

| Prop | Type | Default | Description |
| --- | --- | --- | --- |
| `code` | `string` | required | Source text to highlight. |
| `language` | `string` | inferred from `fileName` | Language name or alias (`tsx`, `swift`, `rust`, `diff`, `bash`, …). |
| `fileName` | `string` | | Header label; its extension picks the language when `language` is unset. |
| `theme` | `'auto' \| 'light' \| 'dark' \| CodeTheme` | `'auto'` | `'auto'` follows the system appearance; a `CodeTheme` is a custom palette. |
| `showLineNumbers` | `boolean` | `false` | Shows a line number gutter. |
| `highlightLines` | `readonly number[]` | | 1-based lines to highlight. |
| `style` | `CSSProperties` | | Merged onto the outer frame. |

## Diff viewer

`Diff` from `one/ui` renders a split or stacked diff. Pass `oldFile` and `newFile` to compute the hunks and word-level highlights, or a unified `patch` string. A diff over 200 rows renders through `UI.VirtualList`.

```tsx fileName=components/ReviewDiff.tsx
import * as UI from 'one/ui'

export function ReviewDiff({ before, after }: { before: string; after: string }) {
  return (
    <UI.Diff
      oldFile={{ path: 'components/Header.tsx', content: before }}
      newFile={{ path: 'components/Header.tsx', content: after }}
      layout="auto"
      theme="auto"
      renderAnnotation={(line) =>
        line.type === 'add' && line.newLine === 5 ? (
          <div style={{ padding: '8px 14px', fontSize: 12 }}>
            Looks good, handles 99+ overflow cleanly.
          </div>
        ) : null
      }
    />
  )
}
```

### `UI.Diff` props

| Prop | Type | Default | Description |
| --- | --- | --- | --- |
| `oldFile` | `{ path?: string; content: string; language?: string }` | | The file before the change. |
| `newFile` | `{ path?: string; content: string; language?: string }` | | The file after the change. Its `path` is the header label. |
| `patch` | `string` | | A unified diff (`@@ -a,b +c,d @@`) to show instead of diffing `oldFile` and `newFile`. |
| `language` | `string` | from the files | Highlighting language; otherwise the files' `language`, then the path's extension. |
| `layout` | `'auto' \| 'split' \| 'stacked'` | `'auto'` | `'auto'` is split when the window is 860 px or wider and stacked below that. |
| `theme` | `'auto' \| 'light' \| 'dark' \| CodeTheme` | `'auto'` | As on `Code`. |
| `showLineNumbers` | `boolean` | `true` | Shows the old and new line number gutters. |
| `context` | `number` | `3` | Unchanged lines kept around each change when diffing `oldFile` and `newFile`. |
| `renderAnnotation` | `(line: DiffLine) => ReactNode` | | Renders a comment or review widget under a line. |
| `maxHeight` | `number` | | Caps the height; a diff over 200 rows is exactly this tall, 520 px when unset. |
| `style` | `CSSProperties` | | Merged onto the outer frame. |

## Low-level API

`one/code` tokenizes code, highlights streamed chunks, computes diffs and parses unified patches, for loaders, workers and your own renderers.

```ts fileName=lib/diffSummary.ts
import { createCodeHighlighter, diffFiles, parseUnifiedDiff, tokenizeCode } from 'one/code'

// one array of scoped tokens per line
const lines = tokenizeCode('export const answer = 42', 'ts')

// streamed text, such as a model's reply: push returns the lines completed so far
const highlighter = createCodeHighlighter('tsx')
const committed = highlighter.push('const x = 1\nconst y = ')
const remaining = highlighter.flush()
highlighter.dispose()

// a Myers line diff with word-level spans on changed lines
const hunks = diffFiles('const n = 1\n', 'const n = 2\n', { context: 3 })

// a unified diff, such as git's
const parsed = parseUnifiedDiff('@@ -1,1 +1,1 @@\n-old\n+new\n')
```

`push` holds back a line until its newline arrives, `flush` returns the rest, and `reset` starts a new stream. Pass `{ intraline: false }` to `diffFiles` to skip the word-level spans.

### Scopes

Both highlighters give each token one of the same scopes: `plain` or one of 13 highlighted scopes (`keyword`, `string`, `number`, `comment`, `function`, `type`, `property`, `tag`, `attribute`, `operator`, `punctuation`, `inserted`, `deleted`). A `CodeTheme` colors the 13, so a theme or a custom renderer looks the same on the web, the server and native.
