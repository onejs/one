---
title: "Dev tools"
description: "Inspect routes, slow and synchronous renders, native iOS render highlights, One.Profiler traces, and off-thread worker performance."
---

In development, One adds a Dev Tools overlay with a Source Inspector and a plugin API to the web app, and a dev menu with marked-screenshot feedback to the iOS app. On iOS, render highlights and `One.Profiler` show where frame time goes.

## Web Dev Tools overlay

During `one dev`, press **Alt+Space** (Option+Space on macOS) to open the Dev Tools menu and search it for a panel:

- **SEO Preview**: title, description, Open Graph tags and missing-tag warnings
- **Route Info**: pathname, segments, dynamic params and search params
- **Loader Timing**: module load time and execution waterfall
- **Errors**: error boundary and loader errors as they happen

The menu also clears cookies, local and session storage, IndexedDB, caches and service workers, reloads the page, and copies the URL or route info. **Escape** closes the menu or panel.

### Source Inspector and input recording

Hold **Option** (Alt on Windows and Linux) for 0.8 seconds, or press **Alt+I**, then hover over an element to highlight its source file and line (`data-one-source`). Click it to **Open** the file in your editor, **Copy** a snapshot of the element, its source chain and the page state, or **Record** your input as a compact interaction log for a bug report or a coding agent; tap Option to stop and copy the log. The editor is `devtools.editor`, else `LAUNCH_EDITOR`, `VISUAL` or `EDITOR`, else the first of `code`, `cursor`, `zed`, `subl`, `idea` and `vim` on your `PATH`.

### Extending the web panel

Export a plugin with `defineDevtoolsPlugin` from `one/devtools` and list its path in `one.config.ts`:

```ts fileName=devtools/inspector.web.ts
import { defineDevtoolsPlugin } from 'one/devtools'

export default defineDevtoolsPlugin({
  name: 'state-inspector',
  title: 'State Inspector',
  category: 'Debug',
  panel: {
    mount(root) {
      root.textContent = 'Inspector ready'
      return () => {
        root.textContent = ''
      }
    },
  },
})
```

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  devtools: {
    inspector: true,
    editor: 'cursor',
    plugins: ['./devtools/inspector.web.ts'],
  },
} satisfies OneProjectOptions
```

Set `devtools: false` to turn off the overlay and the Source Inspector, or `inspector: false` to turn off only the inspector.

## Native iOS render highlights

On iOS, turn on **Render Highlights** in the dev menu. Each commit then outlines the views it changed with a `CALayer` that takes no touches:

- **Red (`Sync`)**: a synchronous commit outside a transition, which blocks input and scrolling.
- **Amber (`Slow`)**: a commit over the frame budget, labelled with its component time.
- **Blue (`Transition`)**: an interruptible `startTransition` commit.

Highlights fade out over 400 ms and never intercept touch hit-testing. Combined with `One.Profiler.snapshot().topReactComponents`, they show which components re-rendered, how many commits fired, and whether work was synchronous or deferred.

## Concurrency workflow: keep the main thread clear

When render highlights flag synchronous commits or the profiler shows dropped frames:

1. **Move heavy computation off the main thread with `'use background'`**: Extract parsing, filtering, sorting, diffing, or Markdown/JSON processing into a top-level `export async function` with `'use background'` so One runs it in a dedicated worker on both web and native.
2. **Wrap non-urgent UI updates in `startTransition`**: Keep direct input (typing, dragging, tab selection) synchronous while wrapping derived list updates, search filtering, and route switches in React's `startTransition`.
3. **Avoid re-rendering for continuous motion**: Bind drag offsets, scroll progress, and animated opacity/transforms to `useValue` + the `motion` prop instead of React `useState`.
4. **Virtualize long lists**: Render feeds and chats with `UI.VirtualList` rather than mapping hundreds of items directly.

```ts fileName=lib/filterItems.ts
export async function filterItems(items: { id: string; title: string }[], query: string) {
  'use background'
  const needle = query.trim().toLowerCase()
  if (!needle) return items
  return items.filter((item) => item.title.toLowerCase().includes(needle))
}
```

## Runtime performance profiler

`One.Profiler` works in development and release iOS builds and costs nothing while off. While on, it captures JSC JavaScript sampling, React commit and per-component attribution, and native phases (`JavaScriptTask`, `ReactCommit`, `Mount`, `Layout`, `CSS`, `Text`, `Markdown`, `Image`, `CACommit`, `Frame`, `DroppedFrames`) on one monotonic clock.

```tsx
import { One } from 'one'

// Start and stop programmatically
One.Profiler.start({ durationMs: 5000 })
const snapshot = One.Profiler.snapshot()

// Render the native UIKit HUD (drawn outside React so it causes zero React commits)
export function PerfHud() {
  return <One.Profiler.Overlay position="top-right" />
}
```

You can also start captures via launch environment variables (`ONE_PROFILE=1`, `ONE_PROFILE_DURATION=5`, `ONE_PROFILE_OVERLAY=1`), the iOS dev menu, or a custom URL (`<scheme>://__one_profiler/start?duration=5`). Each capture outputs a V8 `.cpuprofile`, a Chrome Trace Event `.trace.json`, and a `.summary.json` report.

## iOS dev menu and feedback

In iOS development builds, open the dev menu with a four-finger tap, **Cmd+D** in the simulator or a shake; a four-finger double tap reloads. The menu has **Feedback**, **Start Performance Profile**, **Show Performance Overlay**, **Reload**, a **Render Highlights** switch and **Sync & Slow Renders**, which lists recent blocking renders with the component and the hook that caused them.

**Feedback** freezes the screen so you can circle an issue, add a typed or dictated note, and submit it to `one dev`. Reports save under `.one/feedback/` with the marked screenshot, element component names under the marks, route, recent errors, and device metadata. Inspect or resolve them via `one feedback list` or through the `one_feedback_*` tools in `one mcp`.

To collect feedback in a release build, opt in explicitly:

```ts fileName=lib/devMenu.ts
import { configureDevMenu } from 'one'

configureDevMenu({
  enabled: true,
  submitFeedback: async ({ report, screenshot }) => {
    const response = await fetch('https://example.com/feedback', {
      method: 'POST',
      body: JSON.stringify({ report, hasScreenshot: screenshot !== null }),
    })
    if (!response.ok) throw new Error(`feedback failed: ${response.status}`)
  },
})
```
