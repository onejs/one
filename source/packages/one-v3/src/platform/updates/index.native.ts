import { NitroModules } from 'react-native-nitro-modules'
import { createNativeUpdates } from './nativeUpdates'
import type { OneUpdates } from '../specs/OneUpdates.nitro'

export type {
  UpdateAsset,
  UpdateManifest,
  UpdateMetadataValue,
  UpdatesApi,
  UpdatesCheckResult,
  UpdatesFetchResult,
  UpdatesStagedSubscription,
} from './types'

const driver = NitroModules.hasHybridObject('OneUpdates')
  ? NitroModules.createHybridObject<OneUpdates>('OneUpdates')
  : undefined
export const Updates = createNativeUpdates(() => driver)
