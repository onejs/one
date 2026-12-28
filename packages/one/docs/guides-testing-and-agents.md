---
title: "Testing and agents"
description: "Run one check, write cross-platform *.one.test.ts suites, audit production builds with one verify, and wire coding agents through one mcp."
---

People, CI and coding agents verify a One app with the same four commands: `one check` for portability and types, `one test` for interaction tests on every target, `one verify` for a production web audit, and `one mcp` to give an agent the docs and checks.

## 1. Static portability checks

Run `one check` before testing or building. It reports TypeScript errors, browser-only globals (`window`, `document`) in shared files, CSS that native does not support, and invalid `'use background'` functions:

```bash
# Check all targets
one check

# Check one target or emit JSON for CI and agents
one check --target ios
one check --format json

# Apply the unambiguous JSX attribute renames
one check --fix
```

## 2. Write cross-target tests

Tests live in `*.one.test.ts` files in the project root or `tests/`. The same test runs headless, in Chromium through Playwright, on the iOS Simulator, on macOS, on Android and on Linux:

```ts fileName=tests/notes.one.test.ts
import { expect, open, test } from 'one/test'

test('creates and filters a note', async () => {
  const app = await open({
    path: '/',
    width: 390,
    height: 844,
    appearance: 'dark',
    storage: { onboardingComplete: '1' },
    fetch: {
      '/api/notes': {
        status: 200,
        body: JSON.stringify([{ id: '1', title: 'Welcome' }]),
      },
    },
  })

  await app.getByRole('textbox', { name: 'New note' }).fill('Buy coffee')
  await app.getByRole('button', { name: 'Add' }).tap()
  await app.clock.settle()

  await expect(app.getByText('Buy coffee')).toExist()
})
```

- Locators: `app.getByRole(role, { name? })`, `app.getByTestId(id)` and `app.getByText(text)`, each with `tap()`, `fill(text)`, `count()` and `text()`.
- Assertions: `toExist()`, `toHaveCount(n)`, `toHaveText(str)`, `toBe(value)` and `toEqual(value)`.
- Clock: `await app.clock.advance(ms)` steps frames exactly in headless runs and waits that long on real targets; `await app.clock.settle()` waits until the screen is at rest.
- Captures: `await app.screenshot(name)` saves a PNG on every target except headless, and `await app.record(name, run)` saves an MP4 on iOS and Android. See [Screenshots and recordings](testing.md#screenshots-and-recordings).

## 3. Run `one test` across targets

Use `one test --grep <pattern>` (or `-g`) to run cases whose names match a regular expression.
If a `getByRole` assertion fails, the report shows the requested role and name alongside rendered roles and names from the app.

```bash
# Headless (default, fastest)
one test

# Web (Playwright Chromium) with FPS sampling
one test --target web --fps

# Booted iOS Simulator
one test --target ios --device <UDID> --app ./build-ios-sim/MyApp.app

# macOS desktop app
one test --target macos --app ./build-macos/MyApp.app

# Android emulator or device
one test --target android --device <ADB_SERIAL> --bundle-id com.example.myapp

# Linux desktop app
one test --target linux --app ./build-linux/linux/run
```

Pass `--json` for machine-readable output, and `--url http://localhost:3000` to test a web server that is already running. See [Testing](testing.md#running-one-test) for every target's options.

## 4. One-command production audit

Run `one verify` in CI or before a web release:

```bash
one verify --fps
```

`one verify` builds the production web app and runs every `*.one.test.ts` file in Chromium. It audits every static page and one path per dynamic route at `390px` and `1024px` in light and dark. For dynamic pages it uses a generated path when available and a synthetic parameter such as `sample` otherwise. The audit checks:

- Interactive controls without an accessible name
- Horizontal overflow and clipped text, at 100% and 200% text size
- Uncaught page errors
- Wheel scrolling that moves the page, with at most 10% of frames over the refresh budget

`one verify --json` reports the selector, component, measured scroll and client widths, and their difference for each overflow. For page overflow, the widths are measured at the viewport and the selector points to the element that extends beyond it.

## 5. Wire coding agents with `one mcp` and feedback reports

An app made with `one create` has an `AGENTS.md`, and every `one` command keeps One's docs current in `.one/docs/`. Point your editor or coding agent at `one mcp` over stdio:

```json fileName=.mcp.json
{
  "mcpServers": {
    "one": {
      "command": "one",
      "args": ["mcp"]
    }
  }
}
```

Its tools are `one_docs_list`, `one_docs_read`, `one_docs_search`, `one_check`, `one_verify`, `one_capture`, `one_feedback_list`, `one_feedback_get` and `one_feedback_resolve`.

In an iOS development build, open the dev menu (**Cmd+D** or a four-finger tap) and tap **Feedback** to freeze the screen, circle a problem and add a note. The report is saved in `.one/feedback/` with the marked screenshot, the component names under the marks, the route and recent errors, for you or an agent to read and resolve with `one feedback` or over MCP.

To collect feedback from a release or TestFlight build, turn it on and send reports to your server:

```ts fileName=lib/devMenu.ts
import { configureDevMenu } from 'one'

configureDevMenu({
  enabled: true,
  submitFeedback: async ({ report, screenshot }) => {
    const response = await fetch('https://example.com/api/feedback', {
      method: 'POST',
      body: JSON.stringify({ report, hasScreenshot: screenshot !== null }),
    })
    if (!response.ok) throw new Error(`feedback failed: ${response.status}`)
  },
})
```

## Related

- [Testing, verification, and MCP reference](testing.md)
- [TypeScript and one check](typescript.md)
- [CLI overview](cli.md)
- [Dev tools, profiling, and concurrency](dev-tools.md)
