import { ProcessInfo } from 'one/ios/Foundation/ProcessInfo'
import { UIDevice } from 'one/ios/UIKit/UIDevice'
import { isSimulatorEnvironment, normalizeVendorId } from './map'
import type { DeviceInfo } from './contracts'

export { Calendar } from 'one/ios/Foundation/Calendar'
export { DateFormatter } from 'one/ios/Foundation/DateFormatter'
export { Locale, Locale_Components } from 'one/ios/Foundation/Locale'
export { Measurement } from 'one/ios/Foundation/Measurement'
export { MeasurementFormatter } from 'one/ios/Foundation/MeasurementFormatter'
export { NotificationCenter } from 'one/ios/Foundation/NotificationCenter'
export { NSLocale } from 'one/ios/Foundation/NSLocale'
export { NSNotification_Name } from 'one/ios/Foundation/NSNotification'
export { OperationQueue } from 'one/ios/Foundation/OperationQueue'
export { TimeZone } from 'one/ios/Foundation/TimeZone'
export { UnitTemperature } from 'one/ios/Foundation/UnitTemperature'

export async function getInfo(): Promise<DeviceInfo> {
  const device = await UIDevice.current
  return {
    model: await device.model,
    systemName: await device.systemName,
    systemVersion: await device.systemVersion,
    interfaceIdiom: await device.userInterfaceIdiom,
    isSimulator: isSimulatorEnvironment(ProcessInfo.processInfo.environment),
    vendorIdentifier: normalizeVendorId(await device.identifierForVendor),
  }
}
