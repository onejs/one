import { createNativeCore, type NativeSurfaceBridge } from '../core/ios/native-core'
import { observeNativeContainer, queueNativeContainer } from '../ios/container-events'

export function createMacNativeCore(bridge?: NativeSurfaceBridge) {
  return Object.assign(createNativeCore('macos', false, bridge), {
    observeNativeContainer,
    queueNativeContainer,
  })
}
