---
title: Localization
description: Read preferred locales and calendars, and follow system changes with React hooks
---

`One.Localization` reads the user's preferred languages and formatting
settings. `getLocales()` and `getCalendars()` return them synchronously;
the `useLocales` and `useCalendars` hooks return the same values and
update when the user changes language, region or time zone. No
permission is needed.

It works on iOS, macOS, Android and web. Linux has no implementation:
`One.Localization` and both hooks are missing there.

## Usage

```tsx
import { One, useCalendars, useLocales } from 'one'

const locales = One.Localization.getLocales()
const calendars = One.Localization.getCalendars()

function LocalTime({ when }: { when: Date }) {
  const [locale] = useLocales()
  const [calendar] = useCalendars()
  const label = new Intl.DateTimeFormat(locale.languageTag, {
    ...(calendar.timeZone ? { timeZone: calendar.timeZone } : {}),
    hour: 'numeric',
    minute: '2-digit',
  }).format(when)

  return <span>{label}</span>
}
```

Both reads always return at least one entry, so you can destructure the
first one directly. The hooks are named imports from `one`, not methods on
`One.Localization`. Your app supplies the translations; this API tells you
which language and formats to use.

## Right-to-left layouts

Set the document element's `dir` attribute to lay the app out in its language's
direction, as on the web:

```tsx
import { One } from 'one'

const [locale] = One.Localization.getLocales()
document.documentElement?.setAttribute('dir', locale.textDirection)
```

Pages follow it. On iOS the tab bar, stack and sheets follow it too: tab
order, the back swipe edge, and push and sheet animations. Remove the
attribute to follow the system again.

iOS starts an app right to left only for a language its Info.plist lists in
`CFBundleLocalizations`, so list the languages your app supports:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'Atlas' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.atlas',
        infoPlist: { CFBundleLocalizations: ['en', 'ar', 'he'] },
      },
    },
  },
} satisfies OneProjectOptions
```

## API reference

<PropsTable
  title="One.Localization"
  source="localization/types.ts#Localization"
  data={[
    {
      "name": "getLocales",
      "type": "() => [Locale, ...Locale[]]",
      "description": "Read preferred locales in priority order, with at least one entry."
    },
    {
      "name": "getCalendars",
      "type": "() => [Calendar, ...Calendar[]]",
      "description": "Read calendar preferences, with at least one entry."
    }
  ]}
/>

| Hook | Returns |
| --- | --- |
| `useLocales()` | `[Locale, ...Locale[]]`, refreshed on platform changes |
| `useCalendars()` | `[Calendar, ...Calendar[]]`, refreshed on platform changes |

<PropsTable
  title="Locale"
  source="localization/types.ts#Locale"
  data={[
    {
      "name": "languageTag",
      "type": "string",
      "description": "BCP 47 language tag, such as en-US or zh-Hant-TW."
    },
    {
      "name": "languageCode",
      "type": "string | null",
      "description": "Language subtag, such as en or zh."
    },
    {
      "name": "languageScriptCode",
      "type": "string | null",
      "description": "Explicit script subtag, such as Hant; null when absent."
    },
    {
      "name": "regionCode",
      "type": "string | null",
      "description": "Formatting region selected by the device."
    },
    {
      "name": "languageRegionCode",
      "type": "string | null",
      "description": "Region associated with this preferred language."
    },
    {
      "name": "currencyCode",
      "type": "string | null",
      "description": "Currency code for the formatting region."
    },
    {
      "name": "currencySymbol",
      "type": "string | null",
      "description": "Currency symbol for the formatting region."
    },
    {
      "name": "languageCurrencyCode",
      "type": "string | null",
      "description": "Currency code associated with this language locale."
    },
    {
      "name": "languageCurrencySymbol",
      "type": "string | null",
      "description": "Currency symbol associated with this language locale."
    },
    {
      "name": "decimalSeparator",
      "type": "string | null",
      "description": "Separator used between whole and fractional digits."
    },
    {
      "name": "digitGroupingSeparator",
      "type": "string | null",
      "description": "Separator used between groups of digits."
    },
    {
      "name": "textDirection",
      "type": "'ltr' | 'rtl'",
      "description": "Writing direction for the language."
    },
    {
      "name": "measurementSystem",
      "type": "'metric' | 'us' | 'uk' | null",
      "description": "Measurement system selected by the device."
    },
    {
      "name": "temperatureUnit",
      "type": "'celsius' | 'fahrenheit' | null",
      "description": "Temperature unit selected by the device."
    }
  ]}
/>

<PropsTable
  title="Calendar"
  source="localization/types.ts#Calendar"
  data={[
    {
      "name": "calendar",
      "type": "string | null",
      "description": "Unicode calendar type, such as gregory or buddhist."
    },
    {
      "name": "timeZone",
      "type": "string | null",
      "description": "System time zone identifier, such as Pacific/Honolulu."
    },
    {
      "name": "uses24hourClock",
      "type": "boolean | null",
      "description": "Whether the device uses a 24-hour clock."
    },
    {
      "name": "firstWeekday",
      "type": "number | null",
      "description": "First day of the week, with Sunday 1 and Saturday 7."
    }
  ]}
/>

Unknown optional values are `null`. Locale preferences can differ from
language preferences: on iOS, number separators, currency, measurement,
and temperature follow the device's formatting settings even when its
first preferred language names a different region.

## Platform differences

| | iOS, macOS | Web |
| --- | --- | --- |
| Source | System locale and calendar | `Intl` and `navigator.languages` |
| Hooks update on | Locale and time zone changes | The `languagechange` event only |
| Currency, units, separators | System settings | Currency and units `null` |
| 24-hour clock, first weekday | System settings | `null` when the browser does not expose them |

Snapshot reads never subscribe; each hook subscribes on mount and
unsubscribes on unmount. iOS relaunches the app when the user changes its
language in Settings. On web the hooks do not notice a time zone change.
During server rendering every read returns the `en-US` fallback.

## Migration from Expo

Replace Expo Localization's `getLocales()` and `getCalendars()` with
`One.Localization.getLocales()` and `One.Localization.getCalendars()`.
Import `useLocales` and `useCalendars` from `one`; the hook names and the
`Locale` and `Calendar` field names stay the same.

For the older combined asynchronous snapshot, see
[`One.Device.getLocalizationInfo`](device.md). Use Localization when
you need the preferred locale list or reactive formatting preferences.
