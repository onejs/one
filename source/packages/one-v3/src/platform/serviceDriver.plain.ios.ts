import { createNativeHybrid, prepareNativeHybrid } from './nativeHybrid'
import type { HybridObject } from 'react-native-nitro-modules'

export function createNativeService<T extends HybridObject<{}>>(name: string): T {
  return createNativeHybrid(
    name,
    (value): value is T =>
      value != null &&
      typeof value === 'object' &&
      'name' in value &&
      value.name === name,
  )
}

export function prepareNativeService(name: string): Promise<void> {
  return prepareNativeHybrid(name)
}

export function hasNativeService(name: string): boolean {
  const proxy: unknown = Reflect.get(globalThis, 'NitroModulesProxy')
  return Boolean(
    proxy &&
    typeof proxy === 'object' &&
    'hasHybridObject' in proxy &&
    typeof proxy.hasHybridObject === 'function' &&
    proxy.hasHybridObject(name),
  )
}

export function isAndroid(): boolean {
  return process.env.ONE_PLATFORM === 'android'
}

export function isIOS(): boolean {
  return process.env.ONE_PLATFORM === 'ios' || process.env.ONE_PLATFORM === 'macos'
}

export function registerAndroidHeadlessTask(): void {}
