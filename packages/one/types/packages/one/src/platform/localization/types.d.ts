export interface Locale {
    languageTag: string;
    languageCode: string | null;
    languageScriptCode: string | null;
    regionCode: string | null;
    languageRegionCode: string | null;
    currencyCode: string | null;
    currencySymbol: string | null;
    languageCurrencyCode: string | null;
    languageCurrencySymbol: string | null;
    decimalSeparator: string | null;
    digitGroupingSeparator: string | null;
    textDirection: 'ltr' | 'rtl';
    measurementSystem: 'metric' | 'us' | 'uk' | null;
    temperatureUnit: 'celsius' | 'fahrenheit' | null;
}
export interface Calendar {
    calendar: string | null;
    timeZone: string | null;
    uses24hourClock: boolean | null;
    firstWeekday: number | null;
}
export interface Localization {
    getLocales(): [Locale, ...Locale[]];
    getCalendars(): [Calendar, ...Calendar[]];
}
