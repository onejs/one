---
title: App Icon
description: Let people choose a bundled alternate app icon
---

`One.AppIcon` reads and changes the home screen icon. The primary icon and
every alternate ship in the binary, so an over-the-air update cannot add
one to an installed app.

On iOS it calls `setAlternateIconName` on the shared application. On
Android it enables one launcher `activity-alias` and disables the rest. On
web `isSupported` resolves false, the current name is an empty string, and
`setIcon` does nothing.

## Usage

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'MyApp',
    icon: { source: 'assets/icon.svg', backgroundColor: '#154a9c' },
  },
  native: {
    app: {
      alternateIcons: {
        Blue: { source: 'assets/icon-blue.svg', backgroundColor: '#154a9c' },
        Orange: { source: 'assets/icon-orange.svg', backgroundColor: '#d95918' },
      },
      ios: { bundleId: 'com.example.myapp' },
    },
  },
} satisfies OneProjectOptions
```

Each source is a square image at least 1024 pixels wide. The
`alternateIcons` keys are the names `setIcon` takes: identifiers other than
`AppIcon` or `Primary`, unique ignoring case. Prebuild creates the iOS icon
sets and selects them in the Alternate App Icon Sets build setting; on
Android it writes each icon's launcher images, the launcher aliases, and the
forwarding activity described below. Rebuild the native app after changing
icon configuration.

### Dark and tinted icons

iOS 18 draws the home screen icon in dark and tinted appearances. Give
`icon` (or any alternate) a `dark` and a `tinted` entry and prebuild
writes them into the icon set beside the light one:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'MyApp',
    icon: {
      source: 'assets/icon.svg',
      backgroundColor: '#154a9c',
      dark: { source: 'assets/icon-dark.svg' },
      tinted: {},
    },
  },
} satisfies OneProjectOptions
```

Each entry is optional and takes its own `source` and `backgroundColor`.
A missing `source` reuses the primary one. Dark keeps the source's
transparency unless you give it a `backgroundColor`, so the system
supplies its dark ground. Tinted is flattened to grayscale on black (or
its `backgroundColor`) for the system to tint. Older iOS versions and
Android ignore both.

```tsx
import { One } from 'one'

if (await One.AppIcon.isSupported()) {
  const current = await One.AppIcon.getCurrentName()
  if (current !== 'Orange') await One.AppIcon.setIcon('Orange')
}
```

`getCurrentName` resolves the alternate's name, or undefined for the primary
icon. `setIcon()` with no name restores the primary.

`list` returns the primary icon and then each alternate in config order,
each with a bundled preview image. Prebuild draws the previews from the same
sources as the icons, so a picker needs no second copy of the art:

```tsx
import { One } from 'one'

function IconChoices() {
  return One.AppIcon.list().map(({ name, preview }) => (
    <button type="button" key={name ?? 'primary'} onClick={() => One.AppIcon.setIcon(name)}>
      <img src={preview.uri} style={{ borderRadius: 14 }} alt="" />
    </button>
  ))
}
```

`name` is exactly what `setIcon` takes, so it is `undefined` for the
primary icon. Each preview is a 64-point image source with its size set.
The list is empty on web and when no `alternateIcons` are configured.

## How it works

iOS shows a system alert on every icon change, so call `setIcon` from a
user action while the app is active. Setting the current icon again
resolves without an alert. An unknown name rejects with `E_APP_ICON_INPUT`;
unavailable switching (`E_APP_ICON_UNAVAILABLE`), an inactive app
(`E_APP_ICON_INACTIVE`), a change already in progress (`E_APP_ICON_BUSY`),
and a system failure (`E_APP_ICON_CHANGE`) each reject with their own code.

On Android, prebuild declares one launcher `activity-alias` for the
primary icon (named `Primary`) and one per alternate, and moves the
MAIN/LAUNCHER filter from the real host activity to the primary alias.
Each alias targets a small launcher activity that forwards into the
permanent host activity and finishes before the app renders. Android
finishes activities launched through an alias when that alias is disabled,
so no alias targets the host directly. The primary alias starts enabled and
each alternate starts disabled. The launcher's empty task affinity plus a
new-task flag keeps the host task rooted at the main activity.
`isSupported` needs the primary alias plus at least one alternate.
Alternates use legacy launcher images (only the primary takes
`android.adaptiveIcon`), so Android draws them without an adaptive mask.
Without `alternateIcons` Android reports unsupported, and even restoring the
primary rejects.

## API reference

<PropsTable
  title="Methods"
  source="specs/OneAppIcon.nitro.ts#OneAppIcon"
  data={[
    {
      "name": "isSupported",
      "type": "() => Promise<boolean>",
      "description": "Whether icon switching runs here."
    },
    {
      "name": "getCurrentName",
      "type": "() => Promise<string | undefined>",
      "description": "The installed name. Undefined means primary."
    },
    {
      "name": "setIcon",
      "type": "(name?: string) => Promise<void>",
      "description": "Switch icons. No name restores the primary."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Switch | System alert | Alias swap | No effect |
| Setup | Icon sets | Launcher aliases | None |
| Current | Name, or undefined for primary | Name, or undefined for primary | Empty string |
| Support | Per device | Per manifest | Never |

## Limits and gotchas

- **Bundle every icon.** Alternates ship in the binary only. A name
  without bundled images rejects at the switch.
- **Call from a tap.** The iOS alert needs an active app and a user
  action. A switch while the app is in the background rejects as inactive,
  on Android too.
- **One switch at a time.** Concurrent `setIcon` calls reject as busy;
  await each before offering the next.
- **Android aliases forward, never host.** An alias that targeted the host
  activity directly would close the app on the next switch. Prebuild writes
  the forwarding launcher for you.
- **Rebuild after icon changes.** New images and aliases need a native
  rebuild; a reload is not enough.

## Examples

### Offer an icon picker

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function IconPicker() {
  const [current, setCurrent] = useState<string | undefined>(undefined)
  const [supported, setSupported] = useState(false)

  useEffect(() => {
    One.AppIcon.isSupported().then(setSupported)
    One.AppIcon.getCurrentName().then(setCurrent)
  }, [])

  if (!supported) return null

  async function pick(name: string | undefined) {
    await One.AppIcon.setIcon(name)
    setCurrent(await One.AppIcon.getCurrentName())
  }

  return (
    <>
      {One.AppIcon.list().map(({ name, preview }) => (
        <button type="button"
          key={name ?? 'primary'}
          onClick={() => pick(name)}
          style={{ opacity: current === name ? 1 : 0.5 }}
        >
          <img src={preview.uri} style={{ borderRadius: 14 }} alt="" />
        </button>
      ))}
    </>
  )
}
```

Support gates the whole picker, and re-reading after each switch keeps the
marked icon right even if the system declines the change.

### Restore the primary on sign-out

```tsx
import { One } from 'one'

async function signOut(clearSession: () => Promise<void>) {
  await clearSession()
  if (await One.AppIcon.isSupported()) {
    await One.AppIcon.setIcon()
  }
}
```

The support check skips builds without alternate icons, where restoring the
primary rejects, and web, where it does nothing.
