---
title: "Background work"
description: "Run CPU-heavy async functions off the main JavaScript thread with the 'use background' directive."
---

Put `'use background'` at the top of an exported `async function` and it runs in a worker, off the main JavaScript thread, on web, iOS, macOS, Android, and Linux. The compiler moves the function and the imports only it uses into a worker bundle, so there is no worker file, message code, or extra package to write.

Use it for work that would otherwise stall typing, scrolling, or animation while the app is open. For work the OS schedules while the app is suspended, see [Background Tasks](background-tasks.md).

## Usage

Write a top-level `export async function` whose first statement is `'use background'`:

```ts fileName=lib/search.ts
export type Item = { id: string; title: string; body: string }

export async function filterAndRank(items: Item[], query: string): Promise<Item[]> {
  'use background'
  const needle = query.trim().toLowerCase()
  if (!needle) return items
  return items
    .filter(
      (item) =>
        item.title.toLowerCase().includes(needle) ||
        item.body.toLowerCase().includes(needle),
    )
    .sort((a, b) => a.title.localeCompare(b.title))
}
```

Call it like any async function. Wrapping the state update in `startTransition` keeps the resulting render interruptible:

```tsx fileName=components/SearchList.tsx
import { startTransition, useEffect, useState } from 'react'
import { filterAndRank, type Item } from '../lib/search'

export function SearchList({ items }: { items: Item[] }) {
  const [query, setQuery] = useState('')
  const [results, setResults] = useState<Item[]>(items)

  useEffect(() => {
    let canceled = false
    void filterAndRank(items, query).then((next) => {
      if (canceled) return
      startTransition(() => setResults(next))
    })
    return () => {
      canceled = true
    }
  }, [items, query])

  return (
    <section>
      <input
        value={query}
        onChange={(e) => setQuery(e.currentTarget.value)}
        placeholder="Search items"
      />
      <p>{results.length} matches</p>
    </section>
  )
}
```

## How the compiler transforms `'use background'`

When One compiles a module containing `'use background'`, it:

1. Checks the function against the rules below and fails the build with the file and line of anything it cannot move.
2. Copies the function and the static imports its body uses into a worker entry (`one-background-<hash>.js`).
3. Removes imports that only the background function uses from the app bundle.
4. Replaces the function body in the app bundle with a call into the worker. The call sends the arguments, resolves with the return value, and rejects with an `Error` carrying the thrown error's message.

## Compiler rules and constraints

A background function runs in its own worker, so the build enforces:

| Rule | Requirement |
| --- | --- |
| Top-level named `async function` | Export a top-level, named `async function`. Arrow functions, function expressions, default exports, and generators fail the build. |
| Identifier or rest parameters | Destructured parameters (`{ a, b }`) fail; take one parameter (`input: MyInput`) and destructure inside the body. |
| No outer variables | The body may read its parameters, its own locals, imports, and worker globals. Pass anything else as an argument, or import it from a module the worker can load. |
| Restricted syntax | No JSX, `this`, `import.meta`, or dynamic `import()` in the body, and no local binding named `globalThis`. |
| Cloneable values | Arguments and results must survive `structuredClone`: plain objects, arrays, typed arrays, `ArrayBuffer`, `Map`, `Set`, `Date`, and primitives. |
| Worker globals only | Available without an import: `fetch`, `crypto`, `URL`, `URLSearchParams`, `TextEncoder`, `TextDecoder`, `AbortController`, `structuredClone`, `performance`, `setTimeout`, `clearTimeout`, `queueMicrotask`, `atob`, `btoa`, `console`, `Intl`, and standard built-ins and typed arrays. |

## Platform behavior

| | Web | iOS, macOS, Android, Linux |
| --- | --- | --- |
| Runs in | A module Web Worker per function, closed when no call is pending | A pool of up to two native JavaScript workers, kept between calls |
| Arguments and results | `structuredClone` | Native structured clone |
| A thrown error | Rejects the returned promise | Rejects the returned promise |

## Node and Bun APIs in native apps

Packaged iOS, macOS, Android, and Linux apps run in One's embedded JavaScript runtime rather than Node or Bun. Neither the main bundle nor `'use background'` workers have `node:*` built-ins (such as `node:fs` or `node:child_process`) or `Bun` globals, so `one build` rejects static Node imports in native code. Bun runs only during development and bundling.

For native desktop and mobile capabilities on macOS and other targets:

- **App folders and user-picked files**: use [`One.FileSystem`](file-system.md) for the app's own folders and [`One.DocumentPicker`](document-picker.md) to pick files. On macOS, `One.DocumentPicker.getDirectory()` picks a user folder and returns a persistent `One.FileSystem.Directory` that stays readable and writable across restarts.
- **Arbitrary paths, OS APIs, and subprocesses**: import a `.swift` file directly from TypeScript as described in [Swift and Kotlin](../native-source.md). On macOS, Swift methods can call `Foundation.Process`, `FileManager`, or other system frameworks and return async results to JavaScript.

## Checklist

- Find blocking renders with the red (`Sync`) render highlights on iOS or the slow-render warnings in web Dev Tools ([Background and profiling](../guides-background-and-profiling.md)).
- Move JSON and Markdown parsing, sorting, filtering, diffing, and digests into `'use background'` functions.
- Wrap the state update that receives the result in `startTransition`.
- Drop stale results with a cancellation flag or revision counter in `useEffect`, so an old query never overwrites a newer one.
