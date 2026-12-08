import { createNativeHybrid } from '../nativeHybrid'
import { createNativeUpdates } from './nativeUpdates'
import type { OneUpdates } from '../specs/OneUpdates.nitro'

function isUpdatesDriver(value: unknown): value is OneUpdates {
  return (
    value != null &&
    typeof value === 'object' &&
    'name' in value &&
    value.name === 'OneUpdates'
  )
}

let driver: OneUpdates | undefined
export const Updates = createNativeUpdates(
  () => (driver ??= createNativeHybrid('OneUpdates', isUpdatesDriver)),
)
