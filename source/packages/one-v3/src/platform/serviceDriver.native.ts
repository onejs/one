import { AppRegistry, Platform } from 'react-native'
import { NitroModules, type HybridObject } from 'react-native-nitro-modules'
import { prepareNativeHybrid } from './nativeHybrid'

export function createNativeService<T extends HybridObject<{}>>(name: string): T {
  return NitroModules.createHybridObject<T>(name)
}

export function prepareNativeService(name: string): Promise<void> {
  return prepareNativeHybrid(name)
}

export function hasNativeService(name: string): boolean {
  return NitroModules.hasHybridObject(name)
}

export function isAndroid(): boolean {
  return Platform.OS === 'android'
}

export function isIOS(): boolean {
  return Platform.OS === 'ios'
}

export function registerAndroidHeadlessTask<T>(
  name: string,
  run: (invocation: T) => Promise<void>,
): void {
  if (isAndroid()) AppRegistry.registerHeadlessTask(name, () => run)
}
