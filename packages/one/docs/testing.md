---
title: "Testing"
description: "Write tests once for every target, audit full web builds, and give coding agents the docs over MCP."
---

`one/test` writes tests once for every target, `one test` runs them, `one verify` audits a production web build, and `one mcp` serves the docs and checks to coding agents.

## Writing tests

Tests live in `*.one.test.ts` files in the project root or `tests/`, and import `test`, `open` and `expect` from `one/test`.

```ts fileName=tests/home.one.test.ts
import { expect, open, test } from 'one/test'

test('the counter increments', async () => {
  const app = await open('/')
  await app.getByRole('button', { name: 'Count 0' }).tap()
  await expect(app.getByRole('button', { name: 'Count 1' })).toExist()
})
```

### `open` options and locators

`open(pathOrOptions)` takes a path or an `OpenOptions` object:

- `path`, `width`, `height`, `appearance` (`'light' | 'dark'`)
- `storage` (`Record<string, string>`), `clipboard`, `confirm`, `prompt`
- `fetch` (`Record<string, { body?: string; status?: number; headers?: Record<string, string> }>`), keyed by URL or path. Headless runs reject any request without a stub. Every other target sends it to the network.

Both headless targets and Chromium take every option. The iOS simulator and Android take `path`, `appearance` and `fetch`, and desktop targets take `path` and `appearance`. They throw when a test passes any other option. On iOS, Android and macOS a `path` other than `/` also needs `--scheme`.

These locators each have `tap()`, `fill(text)`, `count()` and `text()`:
- `app.getByRole(role, { name? })`
- `app.getByTestId(id)`
- `app.getByText(text)`

`expect(locator)` has `toExist()`, `toHaveCount(n)` and `toHaveText(str)`; `toBe` and `toEqual` compare values. The locator checks look once. Pass `{ timeoutMs }` to wait for something that arrives later:

```ts
await expect(app.getByText('Saved')).toExist({ timeoutMs: 2000 })
await expect(app.getByRole('listitem')).toHaveCount(3, { timeoutMs: 2000 })
await expect(app.getByTestId('total')).toHaveText('$12', { timeoutMs: 2000 })
```

The check runs again until it passes or the time is up. Only the check repeats, never a tap. Headless tests wait in virtual time, so a long timeout stays fast.

In a native app `fetch` stubs answer the app's JavaScript `fetch` calls, not images, videos or web pages. A path such as `/api/items` matches that path on any server, since native apps request full URLs. The app starts again when a test's stubs differ from the last test's. On Android, build the app without `--signing-key`.

```ts fileName=tests/inbox.one.test.ts
import { expect, open, test } from 'one/test'

test('an empty inbox says so', async () => {
  const app = await open({
    path: '/inbox',
    fetch: { '/api/items': { body: '{"items":[]}' } },
  })
  await expect(app.getByText('Nothing here yet')).toExist()
})
```

### Touch gestures

`app.touch`, `drag`, `swipe`, `longPress` and `doubleTap` work in the iOS Simulator (`one test --target ios`), on Android (`one test --target android`) and in headless iOS runs (`one test --platform ios`). The default headless run and Chromium support locator interactions such as `tap()` and `fill()`.

Use `test(name, run, { targets: ['ios', 'android'] })` for a gesture test that runs on both phones. Add `'headless'` to run it in headless iOS too. That target also matches the default headless run, so pass `--platform ios` there. Omit the options to run a case on every target.

`app.touch(steps)` takes viewport points and times in milliseconds. Start with `down` at zero, add any `move` steps, and finish with `up` or `cancel`. A point can be `{ x, y }` or `{ locator, x?, y? }`, with offsets from the locator's top-left corner. Omit an offset to use the center on that axis. `drag` and `swipe` take two points and optional `durationMs` (300 and 150 ms by default). `longPress` takes a point and optional `durationMs` (600 ms). `doubleTap` takes a point and optional `intervalMs` (100 ms between taps).

An element far off screen has no locator match on Android, so scroll with viewport points first:

```ts fileName=tests/profile.one.test.ts
import { open, test } from 'one/test'

test('the profile button opens settings', async () => {
  const app = await open('/')
  await app.swipe({ x: 200, y: 690 }, { x: 200, y: 215 }, { durationMs: 450 })
  await app.clock.settle()
  await app.getByRole('button', { name: 'Open profile' }).tap()
}, { targets: ['ios', 'android'] })
```

### iOS state and events

`app.native()` and `app.events()` work in the iOS Simulator and in headless iOS runs. Use `{ targets: ['ios'] }` when the assertion depends on UIKit.

```ts tests/composer.one.test.ts
import { expect, open, test } from 'one/test'

test('a downward drag closes the keyboard', async () => {
  const app = await open('/fixtures/composer')
  const draft = app.getByTestId('draft')
  await draft.fill('Short draft')
  await app.clock.settle()
  expect((await app.native()).keyboardFrame !== null).toBe(true)

  await app.drag({ locator: draft, x: 20, y: 12 }, { x: 60, y: 660 })
  await app.clock.settle()
  expect((await app.native()).keyboardFrame).toBe(null)
}, { targets: ['headless', 'ios'] })
```

In headless iOS runs `One.SecureStore` lives in memory and starts empty each time you open the app. An item with `requireAuthentication` or an `accessGroup` throws there, so test those on a device.

`app.native(testId?)` reads the route, keyboard frame, presented menu, and, when requested, an element's focus, selection and scroll offset. Selection uses UTF-16 offsets with an exclusive end. Frames and selection rectangles use viewport points. Scroll offsets use content points. Absent or unavailable values are `null`. Duplicate test IDs throw. `app.events()` reads ordered navigation and haptic events since `open()`. Call `app.clock.settle()` to wait for the work triggered by an action.

### Clock

- `await app.clock.advance(ms)` steps the 60 Hz clock exactly in headless runs, and waits that long on a real target.
- `await app.clock.settle({ timeoutMs? })` waits until the screen is at rest. On a real target that means touches, scrolling, transitions and animations have ended and visible images have loaded, for two frames in a row. On the web it also waits for fonts. In headless runs it runs pending one-shot timers and frames, so a screen that animates continuously needs `advance(ms)` there.

On a real target, `settle()` skips CSS animations that repeat forever. If the screen is still busy after `timeoutMs` (5000 by default), it rejects and names what it was waiting for, such as `a transition` or the URL of an image.

### Screenshots and recordings

```ts tests/profile.one.test.ts
import { open, test } from 'one/test'

test('the profile opens', async () => {
  const app = await open('/profile')
  await app.clock.settle()
  await app.screenshot('profile')

  await app.record('edit-profile', async () => {
    await app.getByRole('button', { name: 'Edit' }).tap()
    await app.clock.settle()
  })
}, { targets: ['ios', 'android'] })
```

- `await app.screenshot(name)` saves a PNG and returns its path. It works on every target except headless, which has no screen.
- `await app.record(name, run)` records an MP4 while `run` executes and returns its path. It works on iOS simulators and Android, where a recording can last up to three minutes. If `run` throws, `record` stops the recording and throws the same error.

Files are saved as `.one/captures/<target>/<name>`, and `one test --json` lists them under `captures` for each test. A second capture with the same name in one run throws.

### Rendering a component to pixels

`renderToPixels` from `one/headless` draws one frame of a component in Bun, without a browser or simulator:

```tsx fileName=card.tsx
import { renderToPixels } from 'one/headless'

const { width, height, rgba } = await renderToPixels(<Card />, {
  width: 600,
  height: 315,
  scale: 2,
})
```

- `width` and `height` are CSS pixels. `scale` (default `1`) multiplies them for the output, so this frame is 1200 by 630.
- `rgba` is a `Uint8Array` with four bytes per pixel (red, green, blue, alpha), row by row from the top. Alpha is not multiplied into the colors.
- The frame is drawn once imported CSS, fonts and images have loaded. Images must be local files or `data:` URLs.
- `timeoutMs` (default `5000`) covers loading and drawing. The promise rejects when it runs out, when an image cannot be loaded, or when the component throws.

## Running `one test`

| Target | Command |
| --- | --- |
| Headless (default) | `one test` (downloads the Stage runtime on first use, or `--runtime <dir>` for an unpacked one; add `--trace` for native-core commit traces) |
| Headless iOS bundle | `one test --platform ios` (compiles with the One native compiler and runs on the Stage runtime, with a virtual clock and a modeled keyboard) |
| Web (Chromium) | `one test --target web --fps` (uses Playwright Chromium; pass `--url http://...` to test a running server) |
| iOS Simulator | `one test --target ios --device <UDID> --app <app bundle>` (or `--bundle-id <id>`; requires a One development app on a booted simulator) |
| macOS | `one test --target macos --app <app bundle>` (requires Accessibility permission) |
| Android | `one test --target android --device <ADB serial> --bundle-id <app ID>` (optional `--app <APK>`) |
| Linux | `one test --target linux --app <built launcher>` (optional `--bundle-id <app ID>`; runs on Linux under Wayland/Sway) |
| Windows x64 | `one test --target windows --app .\.one\native\windows\one-windows-host.exe` (run on Windows after `one build --target windows`) |

Add `--json` for machine-readable output, `--fps` on a real target for frame rate, p95 and CPU, and `--scheme <scheme>` when a native test opens a deep link.

For a compiled simulator test app, set `native.app.ios.diagnostics` to `true` in the test build. The first tap downloads One's build of [AXe](https://github.com/cameroncooke/AXe) into `~/.one/axe` and checks its SHA-256; [build-one-axe.ts](https://github.com/onejs/one/blob/main/source/packages/one-native-engine/scripts/build-one-axe.ts) rebuilds it from source. Use `--scheme` with fixture deep links to keep the app running across cases.

## Auditing with `one verify`

`one verify` builds the production web app once, runs every `*.one.test.ts` file in Chromium, and audits `/` at `390px` and `1024px` in light and dark:

- Interactive controls without an accessible name, from Chromium's accessibility tree
- Horizontal overflow and clipped text, at 100% and 200% text size
- Uncaught page errors
- Wheel scrolling: passes when the page moves and at most 10% of frames exceed the refresh budget

Pass `--json` for structured output, and `--fps` to also sample frame rate during your tests.

## Coding-agent MCP server

`one mcp [--root <app-directory>]` starts an MCP server over stdio.

| MCP tool / resource | Purpose |
| --- | --- |
| `one://docs/<slug>` | Read any bundled One markdown guide as an MCP resource. |
| `one_docs_list` | List all bundled One documentation topics. |
| `one_docs_read` | Read a bundled doc by slug (e.g. `app-model`, `routing`, `testing`, `native`). |
| `one_docs_search` | Search bundled One docs by API name or keyword. |
| `one_check` | Run `one check` on the project and return structured `{ errors, fixed, diagnostics }`. |
| `one_verify` | Run `one verify` on the project and return structured build, test, accessibility, overflow, and scroll audit results. |
| `one_capture` | Run `one capture` and return the capture as JSON plus its PNG (`path`, `target`, `url`, `device`, `app`, `bundleId`, `scheme`, `duration`). |
| `one_feedback_list` | List open dev menu feedback reports (`all: true` includes resolved ones). |
| `one_feedback_get` | Read one report as JSON plus its marked screenshot. |
| `one_feedback_resolve` | Mark a report resolved with a short note. |

## Profiling, render highlights, and concurrency

Keep the main thread clear for input and scrolling across web and native:

| Technique | How it helps |
| --- | --- |
| Web Dev Tools | Captures slow and synchronous renders with component name and hook cause so blocking commits stand out during `one dev`. |
| Native iOS render highlights | Draws a pass-through `CALayer` overlay when profiling is enabled: **Sync** (red) flags blocking commits, **Slow** flags frame-budget overruns with timings, and **Transition** marks interruptible `startTransition` updates. Read timings via `One.Profiler.snapshot().topReactComponents`. |
| Off-thread workers (`'use background'`) | Moves parsing, filtering, sorting, diffing, and heavy transforms into top-level `export async function` declarations that run in a dedicated worker on web and native. |
| Concurrent React updates | Keep direct controls synchronous while wrapping derived list updates, search results, and worker outputs in `startTransition`. Use `useValue` + `motion` for continuous animations, split fast state from action contexts, defer mounting closed sheets and dialogs, and keep layout keys stable. |

Run `one profile` for a five-second capture of a running iOS app. Use `--start` and `--stop` around a scripted gesture, and pass `--source-maps <build-dir>` to resolve stacks to source (the CLI warns if the running binary's `executableUUID` does not match the build directory). Summaries print top native phases, top JS functions, top React components with trigger breakdowns, the top 5 heaviest React commits with root trigger and lane attribution, reparented subtrees, and the worst stall stack.

For iOS performance work:
- Iterate on hot JS/React changes with the dev server first, then validate before/after numbers on paired Release AOT simulator builds (wait for `xcrun simctl bootstatus <udid> -b` before installing, and verify `executableUUID` and route on every capture).
- **Simulator-only cold keyboard stall**: On the iOS Simulator, the first focus of a text input in a fresh app process can stall for 500–1000 ms inside `UIKeyboardImpl` / `TextInputUILibrary` (`_sl_dlopen` or `BKSHIDKeyboardService`). Physical iOS devices do not pay this cost; `one profile` tags it on the worst-stall line so you do not chase simulator-only noise.

See [Dev tools, profiling, and concurrency](dev-tools.md) for `One.Profiler`, iOS dev menu feedback, and Source Inspector details.
