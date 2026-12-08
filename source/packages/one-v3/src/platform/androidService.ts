import { createNativeSourceDriver } from '@one/runtime/android/native-source-driver'
import { rethrowNativeError } from './nativeError'

const driver = createNativeSourceDriver()

export function callAndroidService<Result>(
  service: string,
  method: string,
  options?: object,
): Promise<Result> {
  return driver
    .call(`@one/${service}`, method, JSON.stringify(options ?? {}), '')
    .then((value): Result => JSON.parse(value), rethrowNativeError)
}
