import { ProcessInfo } from 'one/macos/Foundation'
import type { DeviceInfo } from './contracts'

export {
  Calendar,
  DateFormatter,
  Locale,
  Locale_Components,
  Measurement,
  MeasurementFormatter,
  NotificationCenter,
  NSLocale,
  NSNotification_Name,
  OperationQueue,
  TimeZone,
  UnitTemperature,
} from 'one/macos/Foundation'

export async function getInfo(): Promise<DeviceInfo> {
  const { majorVersion, minorVersion, patchVersion } =
    ProcessInfo.processInfo.operatingSystemVersion
  return {
    model: 'Mac',
    systemName: 'macOS',
    systemVersion: `${majorVersion}.${minorVersion}.${patchVersion}`,
    interfaceIdiom: 'mac',
    isSimulator: false,
  }
}
