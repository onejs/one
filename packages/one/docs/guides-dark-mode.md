---
title: "Dark mode"
description: "Implement flicker-free SSR and native light/dark themes with CSS color-scheme, light-dark(), SchemeProvider, and MetaTheme."
---

Light and dark mode use standard CSS (`color-scheme: light dark` and `light-dark()`) on web, iOS, macOS, Android and Linux. `SchemeProvider`, `MetaTheme` and `useUserScheme` from `one` let the user choose light, dark or system, with no flash of the wrong theme on server-rendered pages.

## Define tokens with `color-scheme` and `light-dark()`

Pages on the web, iOS and Android start in light mode, even on a device in dark mode. The starter opts into both schemes with `color-scheme: light dark` on `:root`. That lets text, form fields and placeholders follow the device. Choose foreground and background colors together with `light-dark()`.

```css fileName=routes/theme.css
:root {
  color-scheme: light dark;
  --bg: light-dark(#ffffff, #0a0a0c);
  --surface: light-dark(#f4f4f6, #16161a);
  --text: light-dark(#111114, #f5f5f7);
  --border: light-dark(#e4e4e7, #27272a);
}

html.t_light {
  color-scheme: light;
}

html.t_dark {
  color-scheme: dark;
}
```

Browsers and One's native CSS engine both resolve `light-dark()` against the active `color-scheme`, so no theme provider or runtime style object is needed for colors.

## Wire `SchemeProvider` and `MetaTheme` in your root layout

Mount both in the root layout. `SchemeProvider` adds a small inline script that, before first paint, sets `t_light` or `t_dark` on `<html>` from the saved choice or the system setting, so SSR and SSG pages never flash the wrong theme.

```tsx fileName=routes/_layout.web.tsx
import { MetaTheme, SchemeProvider, Slot } from 'one'

export default function RootLayout() {
  return (
    <html lang="en">
      <head>
        <meta charSet="utf-8" />
        <meta name="viewport" content="width=device-width, initial-scale=1" />
        <MetaTheme lightColor="#ffffff" darkColor="#0a0a0c" />
      </head>
      <body>
        <SchemeProvider>
          <Slot />
        </SchemeProvider>
      </body>
    </html>
  )
}
```

`SchemeProvider` options:

- `defaultScheme`: `'light'` or `'dark'`, used and stored when the user has no saved choice. Omit it to follow the system.
- `forceScheme`: `'light'` or `'dark'`, ignoring the user's choice.
- `getClassName`: the `<html>` class for a scheme (default `(name) => \`t_${name}\``).

## Build a theme toggle with `useUserScheme`

`useUserScheme()` returns `{ setting, value, set }`:

- `setting`: `'light' | 'dark' | 'system'`, the user's saved choice
- `value`: `'light' | 'dark'`, the scheme in effect
- `set(next)`: save and apply a new setting

```tsx fileName=components/ThemeToggle.tsx
import { useUserScheme } from 'one'
import * as UI from 'one/ui'

const order = ['light', 'dark', 'system'] as const

export function ThemeToggle() {
  const { setting, set } = useUserScheme()
  const next = order[(order.indexOf(setting) + 1) % order.length]!

  return (
    <UI.Button aria-label={`Theme: ${setting}`} onClick={() => set(next)}>
      Theme: {setting}
    </UI.Button>
  )
}
```

Outside React, use `getUserScheme()`, `setUserScheme()`, `onUserSchemeChange()` and `getSystemScheme()`; `useSystemScheme()` reads the system scheme alone. All are exported from `one`.
