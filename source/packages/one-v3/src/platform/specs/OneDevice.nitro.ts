import type {
  DeviceInfo,
  LocalizationInfo,
  LocaleInfo,
  CalendarInfo,
} from '../device/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneDevice extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  getInfo(): Promise<DeviceInfo>
  getLocalizationInfo(): Promise<LocalizationInfo>
  // synchronous like expo-localization: the platform answers without i/o.
  getLocales(): LocaleInfo[]
  getCalendars(): CalendarInfo[]
  // fires with no payload when the system locale or time zone changes; the
  // first listener starts the platform observer and the last removal stops
  // it, so a change can never race the subscription. returns its remover.
  addLocalizationListener(listener: () => void): () => void
}
