import type { NativeShareTargetDraft } from '../share-target/types'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneShareTarget extends HybridObject<{ ios: 'swift' }> {
  getDrafts(appGroup: string): Promise<NativeShareTargetDraft[]>
  discardDraft(appGroup: string, submissionId: string): Promise<void>
}
