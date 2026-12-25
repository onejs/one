---
title: "Background workers and profiling"
description: "Keep scrolling and input responsive with 'use background' workers, React startTransition, one/values, native iOS render highlights, and One.Profiler."
---

Smooth UI comes from keeping the main thread free for touch, typing and scrolling. This guide moves heavy work to a worker with `'use background'`, keeps input urgent with `startTransition`, and finds what still blocks with render highlights and `One.Profiler`.

## 1. Move heavy CPU work off the main thread

Put `'use background'` first in a top-level `export async function` to run parsing, filtering, sorting, diffing or search indexing in a background worker, on the web and on native. The build moves the function into its own worker file with only the imports it uses:

```ts fileName=lib/searchItems.ts
export type SearchItem = {
  id: string
  title: string
  body: string
}

export async function searchItems(items: SearchItem[], query: string): Promise<SearchItem[]> {
  'use background'
  const needle = query.trim().toLowerCase()
  if (!needle) return items
  return items.filter(
    (item) =>
      item.title.toLowerCase().includes(needle) || item.body.toLowerCase().includes(needle),
  )
}
```

The build stops on a background function that breaks these rules:

- It is a top-level `export async function name(...)`, not an arrow function or a generator.
- Its parameters are plain identifiers or a rest parameter (`...args`), never destructured.
- It takes and returns values `structuredClone` can copy.
- Its body uses no `this`, JSX, `import()` or `import.meta`, and reads nothing from the module except imports. Pass anything else as an argument.

Packaged native apps (iOS, macOS, Android, and Linux) run `'use background'` workers in One's embedded JavaScript runtime, without `node:*` built-ins or `Bun` APIs. For file I/O or OS subprocesses on macOS, use [`One.FileSystem`](native/file-system.md), [`One.DocumentPicker`](native/document-picker.md), or a direct [`.swift` module import](native-source.md). See [Background work](native/background-computation.md#node-and-bun-apis-in-native-apps) for details.

## 2. Commit worker outputs with `startTransition`

Keep direct input (keystrokes, selection, button presses) synchronous and wrap derived list updates in React's `startTransition`, so typing does not wait for a large list:

```tsx fileName=components/FilterableList.tsx
import * as UI from 'one/ui'
import { startTransition, useEffect, useState } from 'react'
import { searchItems, type SearchItem } from '~/lib/searchItems'

export function FilterableList({ items }: { items: SearchItem[] }) {
  const [query, setQuery] = useState('')
  const [filtered, setFiltered] = useState(items)

  useEffect(() => {
    let cancelled = false
    void searchItems(items, query).then((next) => {
      if (cancelled) return
      startTransition(() => setFiltered(next))
    })
    return () => {
      cancelled = true
    }
  }, [items, query])

  return (
    <section style={{ display: 'flex', flexDirection: 'column', gap: 12, flex: 1 }}>
      <input
        value={query}
        placeholder="Search..."
        onChange={(event) => setQuery(event.target.value)}
      />
      <UI.VirtualList
        items={filtered}
        itemKey={(item) => item.id}
        estimatedRowHeight={44}
        renderItem={(item) => (
          <div style={{ padding: 12 }}>
            <strong>{item.title}</strong>
          </div>
        )}
      />
    </section>
  )
}
```

For continuous motion (drags, scroll progress, opacity and transform springs), bind a `useValue` to the `motion` prop instead of calling `setState` every frame, and render long feeds with `UI.VirtualList`.

For high-frequency UI state such as active selection, sidebar scrubbing, or tab-scoped state shared across a list, store the value in a `one/values` signal (`Values.value(...)`) or read the built-in [`useRouteValues()`](hooks-useRouteValues.md) and [`useWindowValues()`](hooks-useWindowValues.md) signals, and subscribe at each leaf with `useCurrent(useDerive(() => pathname.get() === href, [pathname, href]))` or `useCurrent(useDerive(() => width.get() >= 768, [width]))`. Only the rows or breakpoint consumers whose derived boolean flips re-render, leaving the sidebar, layout shell, and `UI.VirtualList` untouched. Keep `useScreen().screens`, `usePathname()`, `useActiveParams()`, and `useWindowSize()` out of persistent sidebars and list containers.

## 3. Spot blocking commits with render highlights

On iOS, open the dev menu (**Cmd+D** in the simulator, or a four-finger tap) and turn on **Render Highlights**. Each commit then outlines the views it changed, fading out over 400 ms without taking touches:

- **Red (`Sync`)**: a synchronous commit outside a transition, which blocks input and scrolling.
- **Amber (`Slow`)**: a commit over the frame budget, labelled with its component time.
- **Blue (`Transition`)**: an interruptible `startTransition` commit.

**Sync & Slow Renders** in the same menu lists recent blocking renders with the component and the hook that caused them. On the web, **Alt+Space** opens Dev Tools, whose Loader Timing panel shows the loader waterfall.

## 4. Capture production-accurate traces with `One.Profiler`

`One.Profiler` works in debug and release iOS builds and costs nothing while off. It records JavaScript samples, React commit attribution and native phases (`ReactCommit`, `Mount`, `Layout`, `CSS`, `Text`, `Image`, `CACommit`, `Frame`, `DroppedFrames`) on one monotonic clock:

```tsx fileName=components/PerfControls.tsx
import { One } from 'one'
import * as UI from 'one/ui'

export function PerfControls() {
  async function captureFiveSeconds() {
    One.Profiler.start({ durationMs: 5000 })
  }

  function inspectTopComponents() {
    const snapshot = One.Profiler.snapshot()
    console.log(snapshot.topReactComponents)
  }

  return (
    <div style={{ display: 'flex', gap: 8 }}>
      <UI.Button onClick={() => void captureFiveSeconds()}>Profile 5s</UI.Button>
      <UI.Button onClick={inspectTopComponents}>Log top components</UI.Button>
      <One.Profiler.Overlay position="top-right" />
    </div>
  )
}
```

You can also start a capture at launch with environment variables (`ONE_PROFILE=1`, `ONE_PROFILE_DURATION=5`, `ONE_PROFILE_OVERLAY=1`) or with a URL (`<scheme>://__one_profiler/start?duration=5`). Each capture writes a `.cpuprofile`, a Chrome trace `.trace.json` and a `.summary.json` report.

## Related

- [Dev tools, profiling, and concurrency](dev-tools.md)
- [Profiler API](native/profiler.md)
- [Background Work API](native/background-computation.md)
- [VirtualList and scrolling](ui-virtual-list.md)
- [Styling, values, and gestures](styling.md)
