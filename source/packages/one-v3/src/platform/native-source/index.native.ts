import { rethrowNativeError } from '../nativeError'
import { createNativeSourceDriver } from './driver'
import type { OneNativeModules } from '../specs/OneNativeModules.nitro'

let hybrid: Pick<OneNativeModules, 'call'> | undefined

export function callNativeSource(
  module: string,
  method: string,
  args: unknown[],
  contractHash: string,
): Promise<unknown> {
  hybrid ??= createNativeSourceDriver()
  return hybrid
    .call(module, method, JSON.stringify(args), contractHash)
    .then((value) => JSON.parse(value))
    .catch((error: unknown) => {
      try {
        rethrowNativeError(error)
      } catch (coded) {
        if (coded instanceof Error) Object.assign(coded, { module, method })
        throw coded
      }
    })
}
