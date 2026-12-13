---
title: Device
description: Read the current device, OS, and locale snapshot
---

`One.Device` returns a snapshot of the device running your app: model,
operating system, form factor, simulator state, an app-scoped vendor id,
and the effective locale, languages, calendar, time zone, and currency.
It reads system APIs directly and never prompts for permission. For the
installed app's own version, build, and bundle ID, use
[`One.AppInfo`](app-info.md).

On iOS it reads `UIDevice`, `Locale`, and `TimeZone`. On Android it reads
`Build`, the app-scoped `ANDROID_ID`, and the device's locale settings. On web the
browser reports what it may: the platform string, `Intl` locale data, and
preferred languages, with hardware identity left blank.

## Usage

```tsx
import { One } from 'one'

const info = await One.Device.getInfo()
console.log(info.model, info.systemName, info.systemVersion)

const locale = await One.Device.getLocalizationInfo()
console.log(locale.localeIdentifier, locale.timeZoneIdentifier)
```

Both calls are snapshots. For locale and calendar values that update with
system changes, use [Localization](localization.md) and its React hooks.

## How it works

`getInfo` builds a new object on each call. The model is `UIDevice.model`,
a family name such as `iPhone`, not a retail model name. The vendor
identifier is `identifierForVendor`: it can be absent until the person
first unlocks the device, and it changes once all of your apps from the
same vendor are removed. The interface idiom is `'phone'`, `'pad'`, `'tv'`,
`'carPlay'`, `'mac'`, `'vision'`, or `'unspecified'`. `isSimulator` is
true in the iOS simulator.

`getLocalizationInfo` reads the effective locale as a BCP 47 tag, the
preferred language tags, the calendar identifier, the time zone
identifier, the current UTC offset in seconds (positive east of UTC,
reflecting daylight saving time at the moment of the call), and the
currency code when the platform exposes one. On web the locale,
calendar, and time zone come from `Intl.DateTimeFormat`, languages from
`navigator.languages`, and currency stays absent since browsers do not
expose the user's chosen currency. Server rendering returns empty
strings, empty language lists, a zero offset, and no currency.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getInfo",
      "type": "() => Promise<DeviceInfo>",
      "description": "Model, OS, idiom, simulator flag, and vendor id."
    },
    {
      "name": "getLocalizationInfo",
      "type": "() => Promise<LocalizationInfo>",
      "description": "Locale, languages, calendar, time zone, and currency."
    }
  ]}
/>

<PropsTable
  title="Device info"
  source="device/contracts.ts#DeviceInfo"
  data={[
    {
      "name": "model",
      "type": "string",
      "description": "Device family on iOS, Build model on Android."
    },
    {
      "name": "systemName",
      "type": "string",
      "description": "The OS name."
    },
    {
      "name": "systemVersion",
      "type": "string",
      "description": "The OS version string."
    },
    {
      "name": "interfaceIdiom",
      "type": "string",
      "description": "Phone, pad, tv, carPlay, mac, vision, or unspecified."
    },
    {
      "name": "isSimulator",
      "type": "boolean",
      "description": "Simulator or emulator rather than hardware."
    },
    {
      "name": "vendorIdentifier",
      "type": "string",
      "description": "App-scoped vendor id, when available."
    }
  ]}
/>

<PropsTable
  title="Localization info"
  source="device/contracts.ts#LocalizationInfo"
  data={[
    {
      "name": "localeIdentifier",
      "type": "string",
      "description": "Effective locale as a BCP 47 tag."
    },
    {
      "name": "preferredLanguages",
      "type": "string[]",
      "description": "Preferred language tags, best first."
    },
    {
      "name": "calendarIdentifier",
      "type": "string",
      "description": "The calendar identifier."
    },
    {
      "name": "timeZoneIdentifier",
      "type": "string",
      "description": "The time zone identifier."
    },
    {
      "name": "timeZoneOffsetSeconds",
      "type": "number",
      "description": "Current UTC offset, positive east."
    },
    {
      "name": "currencyCode",
      "type": "string",
      "description": "The currency code, when exposed."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Model | Device family | Not implemented | Empty |
| Vendor id | Per vendor | Not in the host | Absent |
| Idiom | System idiom | Not in the host | `'unspecified'` |
| Currency | When the locale has one | Not in the host | Absent |

## Limits and gotchas

- **The vendor id is not an account id.** It can change after reinstalls
  and may be absent before first unlock. Use your own account identity.
- **Snapshots go stale.** Locale, time zone, and offset are read on each
  call. Read them again after the app returns from the background.
- **The model is not a retail name.** It is the family only, so do not
  infer hardware capabilities from it.
- **Web hides hardware.** Browsers do not expose model, version, vendor
  id, or simulator state.

## Examples

### Adapt to tablets

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function useIsPad() {
  const [isPad, setIsPad] = useState(false)

  useEffect(() => {
    One.Device.getInfo().then((info) => {
      setIsPad(info.interfaceIdiom === 'pad')
    })
  }, [])

  return isPad
}
```

The idiom is read once on mount, since it does not change while the app
runs.

### Format with the device time zone

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function LocalTime({ whenMs }: { whenMs: number }) {
  const [label, setLabel] = useState('')

  useEffect(() => {
    One.Device.getLocalizationInfo().then((locale) => {
      setLabel(
        new Intl.DateTimeFormat(locale.localeIdentifier, {
          timeZone: locale.timeZoneIdentifier,
          hour: 'numeric',
          minute: '2-digit',
        }).format(new Date(whenMs))
      )
    })
  }, [whenMs])

  return <span>{label}</span>
}
```

Formatting with the reported locale and time zone matches how the rest of
the device shows times.
