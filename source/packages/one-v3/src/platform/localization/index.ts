import { useEffect, useState } from 'react'
import { FALLBACK_CALENDAR, FALLBACK_LOCALE } from './map'
import type { Calendar, Locale, Localization as LocalizationApi } from './types'

export type { Calendar, Locale, LocalizationApi }

// web entry. same shape as the native entry, read from Intl and navigator:
// currency and measurement are not exposed on the web, so they stay null as
// in expo-localization. on the server every read is the en-US fallback, so a
// route module that imports this renders under SSR and SSG.

// Intl.Locale info is read through getTextInfo()/getWeekInfo(), the only form
// WebKit has, or the older textInfo/weekInfo accessors
function localeInfo(locale: Intl.Locale, name: 'textInfo' | 'weekInfo'): unknown {
  const fields = locale as unknown as Record<string, unknown>
  const read = fields[name === 'textInfo' ? 'getTextInfo' : 'getWeekInfo']
  return typeof read === 'function' ? read.call(locale) : fields[name]
}

function localeFor(tag: string): Locale {
  try {
    const parsed = new Intl.Locale(tag)
    const numbers = new Intl.NumberFormat(tag).formatToParts(1234567.89)
    const part = (type: string) =>
      numbers.find((entry) => entry.type === type)?.value ?? null
    const textInfo = localeInfo(parsed, 'textInfo')
    const direction =
      textInfo && typeof textInfo === 'object' && 'direction' in textInfo
        ? textInfo.direction
        : undefined
    return {
      languageTag: parsed.baseName,
      languageCode: parsed.language ?? null,
      languageScriptCode: parsed.script ?? null,
      regionCode: parsed.region ?? null,
      languageRegionCode: parsed.region ?? null,
      currencyCode: null,
      currencySymbol: null,
      languageCurrencyCode: null,
      languageCurrencySymbol: null,
      decimalSeparator: part('decimal'),
      digitGroupingSeparator: part('group'),
      textDirection: direction === 'rtl' ? 'rtl' : 'ltr',
      measurementSystem: null,
      temperatureUnit: null,
    }
  } catch {
    return { ...FALLBACK_LOCALE, languageTag: tag }
  }
}

function getLocales(): [Locale, ...Locale[]] {
  if (typeof navigator === 'undefined' || !navigator.languages?.length) {
    return [FALLBACK_LOCALE]
  }
  const [first, ...rest] = navigator.languages
  return first === undefined
    ? [FALLBACK_LOCALE]
    : [localeFor(first), ...rest.map(localeFor)]
}

function getCalendars(): [Calendar, ...Calendar[]] {
  if (typeof Intl === 'undefined') return [FALLBACK_CALENDAR]
  try {
    const options = new Intl.DateTimeFormat().resolvedOptions()
    const weekInfo = localeInfo(new Intl.Locale(options.locale), 'weekInfo')
    // a format resolves its hour cycle only when it shows the hour
    const { hourCycle } = new Intl.DateTimeFormat(options.locale, {
      hour: 'numeric',
    }).resolvedOptions()
    const firstDay =
      weekInfo &&
      typeof weekInfo === 'object' &&
      'firstDay' in weekInfo &&
      typeof weekInfo.firstDay === 'number'
        ? weekInfo.firstDay
        : undefined
    return [
      {
        calendar: options.calendar ?? null,
        timeZone: options.timeZone ?? null,
        uses24hourClock:
          hourCycle === undefined ? null : hourCycle === 'h23' || hourCycle === 'h24',
        // weekInfo numbers monday as 1; expo numbers sunday as 1.
        firstWeekday: firstDay === undefined ? null : (firstDay % 7) + 1,
      },
    ]
  } catch {
    return [FALLBACK_CALENDAR]
  }
}

function subscribe(refresh: () => void): (() => void) | undefined {
  if (typeof window === 'undefined') return undefined
  window.addEventListener('languagechange', refresh)
  return () => window.removeEventListener('languagechange', refresh)
}

function useLocales(): [Locale, ...Locale[]] {
  const [locales, setLocales] = useState<[Locale, ...Locale[]]>(() => getLocales())
  useEffect(() => subscribe(() => setLocales(getLocales())), [])
  return locales
}

function useCalendars(): [Calendar, ...Calendar[]] {
  const [calendars, setCalendars] = useState<[Calendar, ...Calendar[]]>(() =>
    getCalendars(),
  )
  useEffect(() => subscribe(() => setCalendars(getCalendars())), [])
  return calendars
}

export const Localization: LocalizationApi = Object.freeze({ getLocales, getCalendars })
export { useCalendars, useLocales }
