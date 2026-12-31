---
title: "Desktop apps"
description: "Build, run and test One apps on macOS, Linux and Windows. Use native windows, menus, shortcuts and platform SDKs."
---

One runs the same React, HTML and CSS on macOS, Linux and Windows. The three hosts share a rendering core and use AppKit, GTK 4 and WinUI for native controls.

## Declaring windows and menus

On macOS and Linux, declare your app's windows in `routes/_desktop.ts` with `defineDesktop` from `one/desktop`. Include a `main` window with its route and default size. Windows opens one app window and ignores `_desktop.ts`.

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

## Platform files for desktop

Use `.desktop.tsx` for a route shared by macOS, Linux and Windows. One resolves desktop routes in this order.

1. Exact OS suffix (`.macos.tsx`, `.linux.tsx` or `.windows.tsx`)
2. `.desktop.tsx`
3. `.native.tsx`
4. Unsuffixed `.tsx`

Web, iOS, and Android never load `.desktop` files.

On macOS, `one/macos` has the AppKit controls. On Linux, `onLinuxDesktopEvent` from `one` subscribes to GTK desktop events, and desktop features include GTK right-click context menus (`Menu` and `ContextMenu`), standard CSS `cursor` values, persisted window size and fullscreen state, and Wayland transient child windows.

## Windows controls and SDK imports

Import `Windows` from `one/desktop` for WinUI buttons, toggles, menus and scroll views. A Windows route can also use the system file picker and read clipboard text directly. These are the first Windows SDK bindings. One generates them from Windows metadata.

```ts fileName=notes.windows.ts
import { Clipboard, StandardDataFormats } from 'one/windows/Windows.ApplicationModel.DataTransfer'
import { FileOpenPicker } from 'one/windows/Windows.Storage.Pickers'
import type { StorageFile } from 'one/windows/Windows.Storage'

export async function chooseNote(): Promise<StorageFile | null> {
  const picker = new FileOpenPicker()
  picker.fileTypeFilter.append('.md')
  return picker.pickSingleFileAsync()
}

export async function pasteText() {
  const item = Clipboard.getContent()
  if (item.contains(StandardDataFormats.text)) return item.getTextAsync()
}
```

Call these functions from a user action in the foreground window. The picker returns a file with `name` and `path`, or `null` if the user cancels. Handle errors from both calls in the app.

## Building and testing

Run `one check --target macos`, `one check --target linux` or `one check --target windows` first. One downloads build support for each target the first time you build it.

- **macOS**: on an Apple Silicon Mac with Xcode, run `one build --target macos --outdir ./build-macos`, and test with `one test --target macos --app ./build-macos/MyApp.app`.
- **Linux**: on Linux `x86_64`, run `one build --target linux --outdir ./build-linux`, start `./build-linux/linux/run`, or run `one test --target linux --app ./build-linux/linux/run`. The app needs a Wayland session with a Vulkan driver, GTK 4 and libadwaita.
- On **Windows x64**, use `one dev --target windows` to open the app and reload it on edits. Build and test the executable from PowerShell.

```powershell
one build --target windows
one test --target windows --app .\.one\native\windows\one-windows-host.exe
```

## Mac releases and updates

A Mac app updates itself with [Sparkle](https://sparkle-project.org). Pass a version, a Developer ID certificate and the address where you will host the update feed:

```bash
one build --target macos --version 1.2.0 --build-number 3 --signing-identity "Developer ID Application: My Company (TEAMID)" --update-feed https://example.com/appcast.xml
```

Download a [Sparkle release](https://github.com/sparkle-project/Sparkle/releases), run its `bin/generate_keys` once to create your update key, and `bin/generate_keys -x sparkle.key` to export the private half. Set these before you build:

| Variable | Value |
| --- | --- |
| `ONE_SPARKLE_DIR` | the folder you extracted Sparkle into |
| `ONE_SPARKLE_PUBLIC_KEY` | the public key `generate_keys` printed |
| `ONE_SPARKLE_PRIVATE_KEY_FILE` | the exported private key file |
| `APPLE_API_KEY_FILE`, `APPLE_API_KEY`, `APPLE_API_ISSUER` | an App Store Connect API key, for notarization |

One embeds Sparkle, signs and notarizes the app, and writes a disk image and a signed `appcast.xml` to `.one/native/macos/release/<build number>`. Upload both to the folder in the feed URL. To publish an update, build with a higher version and build number and upload the new files.

The app needs no code for this. Sparkle asks the user for permission to check for updates, then checks the feed when the app starts, and installs a downloaded update when the app quits. Keep the private key safe and out of your repository. Installed apps accept only updates signed with it.

## Windows packages and updates

Pass a version and a signing certificate to get an installable MSIX package. With `--update-feed`, One also writes the file people open to install the app:

```powershell
one build --target windows --version 1.2.0 --signing-identity "My Company" --update-feed https://example.com/MyApp.appinstaller
```

This writes `MyApp.msix` and `MyApp.appinstaller` in `.one\native`. Upload both to the folder in the URL, and link to `MyApp.appinstaller` from your site. The server must send a `Content-Length` with both, `application/msix` as the type of the first and `application/appinstaller` as the type of the second. Without them Windows can refuse to install the app. To publish an update, build with a higher version and upload both files again. Windows checks the address each time the app starts, downloads a newer version in the background, and uses it the next time the app opens.

`--signing-identity` is the name, full subject or thumbprint of a code signing certificate in the Windows certificate store. Windows installs a package only when the PC trusts its certificate, so use one from a public certificate authority for an app you distribute. Keep the same certificate subject and `native.app.ios.bundleId` across versions. Windows identifies the app by both, and treats a change as a different app.

A packaged app keeps its saved data across updates. Windows deletes that data when the app is uninstalled. Data saved by an unpackaged build stays with that build. The app's name, icon and icon background come from `app` in `one.config.ts`.
