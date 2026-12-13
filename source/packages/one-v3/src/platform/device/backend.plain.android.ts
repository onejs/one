import {
  androidListener,
  callAndroidService,
  callAndroidServiceSync,
} from '../androidService'
import type { CalendarInfo, DeviceInfo, LocaleInfo, LocalizationInfo } from './contracts'

const backend = {
  getInfo: () => callAndroidService<DeviceInfo>('Device', 'getInfo'),
  getLocalizationInfo: () =>
    callAndroidService<LocalizationInfo>('Device', 'getLocalizationInfo'),
  getLocales: () => callAndroidServiceSync<LocaleInfo[]>('Device', 'getLocales'),
  getCalendars: () => callAndroidServiceSync<CalendarInfo[]>('Device', 'getCalendars'),
  addLocalizationListener: androidListener(
    'Device',
    (event): event is true => event === true,
  ),
}

export function deviceNative() {
  return backend
}
