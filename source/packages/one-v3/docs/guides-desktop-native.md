---
title: "Desktop apps"
description: "Build native AppKit and GTK desktop apps with multi-window _desktop.ts declarations, docked windows, menus, and _commands.ts shortcuts."
---

One compiles the same React, HTML and CSS into desktop apps: AppKit on macOS and GTK 4 on Linux, both drawn by the shared C++ layout, CSS, input and rendering core.

## Declaring windows and menus

Declare your app's windows in `routes/_desktop.ts` with `defineDesktop` from `one/desktop`. Include a `main` window with its route and default size.

```ts fileName=routes/_desktop.ts
import { defineDesktop } from 'one/desktop'

export default defineDesktop({
  windows: {
    main: {
      route: '/',
      title: 'Workspace',
      size: [1120, 760],
      snap: 12,
    },
    inspector: {
      route: '/inspector',
      title: 'Inspector',
      size: [360, 540],
      titleBar: 'none',
      background: 'transparent',
      snap: 12,
    },
  },
})
```

- `titleBar: 'none'` creates a borderless window.
- `background: 'transparent'` shapes the window to its painted content.
- `snap` sets the edge-docking distance in points (macOS).

### Opening and docking windows

Open and track windows with `openWindow`, `useWindow`, `useWindows`, `useAppEvent` and `quitApp` from `one/desktop`:

```tsx fileName=components/InspectorButton.macos.tsx
import * as UI from 'one/ui'
import { openWindow, useWindow } from 'one/desktop'

export function InspectorButton() {
  const current = useWindow()

  return (
    <UI.Button
      onClick={() =>
        void openWindow('inspector', {}, { owner: current.ref, presentation: 'window' })
      }
    >
      Open inspector
    </UI.Button>
  )
}
```

On macOS, when both windows declare `snap`, an owned window docks below its owner when there is room. Dragging its title bar detaches it, dragging the owner carries docked windows together, and closing the owner closes its owned windows.

## Application commands and shortcuts

Declare commands once in `routes/_commands.ts` with `defineCommands`, and handle them in React with `useCommand`. They fill the macOS menu bar and the GTK menu bar on Linux. `Mod` is Command on macOS and Control on Linux and the web.

```ts fileName=routes/_commands.ts
import { defineCommands } from 'one'

export default defineCommands({
  'file.new': { label: 'New window', shortcut: 'Mod+N' },
  'search.focus': { label: 'Find', shortcut: 'Mod+K' },
})
```

```tsx fileName=components/WorkspaceShortcuts.tsx
import { useCommand } from 'one'

export function WorkspaceShortcuts({ onFocusSearch }: { onFocusSearch: () => void }) {
  useCommand('search.focus', onFocusSearch)
  return null
}
```

`useCommandShortcut(id)` returns a command's shortcut as the platform's menus print it (`⌘K` on Apple keyboards, `Ctrl+K` elsewhere), for hints and help screens. On the web, a text field keeps the unmodified keys it types with, but an `Escape` it does not handle reaches the window's commands, as it does on macOS.

## Tuning trackpad scrolling

On macOS, Linux and Windows, set these CSS custom properties on the HTML overflow container you want to tune. Nested scrollers keep their defaults unless they declare their own values.

```css
.feed {
  height: 480px;
  overflow-y: auto;
  --one-scroll-tracking: 1.1;
  --one-scroll-momentum: 1.1;
  --one-scroll-deceleration: 1.2;
}
```

Tracking scales movement while your fingers are down. Momentum scales movement after release. Deceleration above 1 slows the coast sooner. Values below 1 soften the slowdown while the host is still sending motion.

Each setting accepts a unitless number greater than 0 and at most 4. Missing or invalid values use 1. With all three at 1, the host keeps its default motion. Discrete wheel steps are unchanged.

macOS uses AppKit momentum phases. Linux uses GTK surface scrolling and kinetic adjustments. On Windows, One estimates release from falling wheel deltas when Windows identifies the source as a touchpad. Devices reported as a mouse keep standard wheel behavior.

## Platform files for desktop

Use `.desktop.tsx` for code shared by macOS and Linux, and `.macos.tsx` or `.linux.tsx` for one OS. On the desktop, a file resolves in this order:

1. Exact OS suffix (`.macos.tsx` or `.linux.tsx`)
2. `.desktop.tsx`
3. `.native.tsx`
4. Unsuffixed `.tsx`

Web, iOS, and Android never load `.desktop` files.

On macOS, `one/macos` has the AppKit controls. On Linux, `onLinuxDesktopEvent` from `one` subscribes to GTK desktop events, and desktop features include GTK right-click context menus (`Menu` and `ContextMenu`), standard CSS `cursor` values, persisted window size and fullscreen state, and Wayland transient child windows.

## Building and testing for macOS and Linux

Run `one check --target macos` or `one check --target linux` first. `one` downloads the build support for each target the first time you build it.

- **macOS**: on an Apple Silicon Mac with Xcode, run `one build --target macos --outdir ./build-macos`, and test with `one test --target macos --app ./build-macos/MyApp.app`.
- **Linux**: on Linux `x86_64`, run `one build --target linux --outdir ./build-linux`, start `./build-linux/linux/run`, or run `one test --target linux --app ./build-linux/linux/run`. The app needs a Wayland session with a Vulkan driver, GTK 4 and libadwaita.
