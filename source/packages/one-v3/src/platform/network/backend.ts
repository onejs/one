import { createNativeService } from '../serviceDriver.native'
import type { OneNetwork } from '../specs/OneNetwork.nitro'

let hybrid: OneNetwork | undefined

export function networkNative(): OneNetwork {
  hybrid ??= createNativeService<OneNetwork>('OneNetwork')
  return hybrid
}
