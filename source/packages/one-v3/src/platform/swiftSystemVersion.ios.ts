import type {} from '@one/runtime/native/hostCallContract'

let version: number | undefined

export function swiftSystemVersion() {
  return (version ??= Number.parseFloat(__peachCall('platformConstants').osVersion))
}
