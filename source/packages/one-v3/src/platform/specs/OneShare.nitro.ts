import type { ShareItemType, ShareItem, ShareResult } from '../share/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneShare extends HybridObject<{ android: 'kotlin' }> {
  share(items: ShareItem[]): Promise<ShareResult>
}
