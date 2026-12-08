---
title: Launch Screen
description: Hold the native launch screen until your app is ready
---

`One.LaunchScreen` keeps the native launch screen up until your startup
work finishes: fonts, session, initial data. By default the launch screen
lifts as soon as the app draws its first content. Call `preventAutoHide`
to hold it, then `hide` when the real first screen is ready.

On iOS `hide` removes the launch storyboard, optionally with a fade. On
Android 12 and later a held system splash is lifted by One, at once or
with a fade, instead of playing the system's own exit animation; older
Android versions draw the launch screen as the window background and
remove it at once. On macOS the launch window stays up until `hide`. On
web and Linux there is no launch screen and both calls do nothing.

## Usage

```tsx
import { One } from 'one'

One.LaunchScreen.preventAutoHide()

async function loadInitialData() {}

async function startApp() {
  try {
    await loadInitialData()
  } finally {
    One.LaunchScreen.hide({ fade: true })
  }
}

void startApp()
```

Call `preventAutoHide` while your modules evaluate, before the first
render. Call `hide` once the app can paint its real first screen.

## How it works

Both methods are synchronous. The hold covers the current launch only,
so call `preventAutoHide` on every cold start that needs it. Without a
hold the launch screen lifts with the first content and `hide` has
nothing to do. Calling `hide` again after the screen is gone is safe, so
`finally` blocks and effects that run twice are harmless.

## API reference

<PropsTable
  title="Methods"
  source="launchScreen/types.ts#LaunchScreen"
  data={[
    {
      "name": "preventAutoHide",
      "type": "() => void",
      "description": "Hold the launch screen past the first content."
    },
    {
      "name": "hide",
      "type": "(options?: LaunchScreenHideOptions) => void",
      "description": "Hide the launch screen. Safe to repeat."
    }
  ]}
/>

<PropsTable
  title="Hide options"
  source="launchScreen/types.ts#LaunchScreenHideOptions"
  data={[
    {
      "name": "fade",
      "type": "boolean",
      "description": "Fade out instead of removing at once. iOS and Android 12+."
    }
  ]}
/>

The standalone host supports `preventAutoHide` and `hide`. In compatibility React Native builds, `Cover` draws the configured launch screen and `artworkWidth` gives the artwork width in points. Pass `artwork={false}` to keep the ground and background image while drawing your own artwork. `Cover` draws its children above the splash.

## Platform differences

| | iOS | Android | macOS | Linux, Web |
| --- | --- | --- | --- | --- |
| Screen | Launch storyboard | System splash | Launch window | None |
| Hold | Until `hide` | Until `hide` | Until `hide` | No effect |
| Fade | Optional | Android 12+ | No | No effect |

## Limits and gotchas

- **Prevent before the first render.** Module evaluation is the last
  safe moment; preventing inside an effect can lose the race with the
  first content.
- **Always hide.** A held launch screen never lifts on its own. Put the
  call in a `finally` so a failed startup still shows the app.
- **The hold is per launch.** Backgrounding and returning does not hold
  it again. Each cold start decides again.

## Examples

### Wait for fonts and session

```tsx
import { useEffect, useState, type ReactNode } from 'react'
import { One } from 'one'

One.LaunchScreen.preventAutoHide()

function Gate({ children }: { children: ReactNode }) {
  const [ready, setReady] = useState(false)

  useEffect(() => {
    async function start() {
      try {
        await Promise.all([loadFonts(), loadSession()])
      } finally {
        setReady(true)
        One.LaunchScreen.hide({ fade: true })
      }
    }
    void start()
  }, [])

  if (!ready) return null
  return <>{children}</>
}

async function loadFonts() {}
async function loadSession() {}
```

The gate renders nothing until startup settles, then shows the app and
its content together.
