import type { HybridObject } from 'react-native-nitro-modules'

export interface OneAppInfo extends HybridObject<{ android: 'kotlin' }> {
  readonly version: string | undefined
  readonly build: string | undefined
  readonly applicationId: string | undefined
}
