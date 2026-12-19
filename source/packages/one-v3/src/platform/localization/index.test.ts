import { afterEach, expect, test } from 'bun:test'
import { Localization } from './index'

const DateTimeFormat = Intl.DateTimeFormat
const prototype = Intl.Locale.prototype as unknown as Record<string, unknown>
const getTextInfo = prototype.getTextInfo
const getWeekInfo = prototype.getWeekInfo

function setDefaultLocale(locale: string) {
  Intl.DateTimeFormat = function (locales?: string, options?: Intl.DateTimeFormatOptions) {
    return new DateTimeFormat(locales ?? locale, options)
  } as typeof Intl.DateTimeFormat
}

afterEach(() => {
  Intl.DateTimeFormat = DateTimeFormat
  prototype.getTextInfo = getTextInfo
  prototype.getWeekInfo = getWeekInfo
  delete prototype.textInfo
  delete prototype.weekInfo
})

Object.defineProperty(globalThis, 'navigator', {
  value: { languages: ['ar-EG', 'de-DE'] },
  configurable: true,
})

test('reads the clock, first weekday and text direction from Intl', () => {
  setDefaultLocale('de-DE')
  const [ar, de] = Localization.getLocales()
  expect([ar.textDirection, de!.textDirection]).toEqual(['rtl', 'ltr'])
  expect(Localization.getCalendars()[0]).toMatchObject({
    uses24hourClock: true,
    firstWeekday: 2,
  })
  setDefaultLocale('en-US')
  expect(Localization.getCalendars()[0]).toMatchObject({
    uses24hourClock: false,
    firstWeekday: 1,
  })
})

test('reads the older textInfo and weekInfo accessors', () => {
  setDefaultLocale('de-DE')
  for (const [name, method] of [
    ['textInfo', 'getTextInfo'],
    ['weekInfo', 'getWeekInfo'],
  ] as const) {
    const read = prototype[method] as (this: Intl.Locale) => unknown
    delete prototype[method]
    Object.defineProperty(prototype, name, {
      get(this: Intl.Locale) {
        return read.call(this)
      },
      configurable: true,
    })
  }
  expect(Localization.getLocales()[0].textDirection).toBe('rtl')
  expect(Localization.getCalendars()[0].firstWeekday).toBe(2)
})
