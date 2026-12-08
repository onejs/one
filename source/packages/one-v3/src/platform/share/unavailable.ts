import { missingNativeBuild } from '../nativeError'
import type { ShareItem, ShareResult } from './contracts'

export type { ShareItem, ShareItemType, ShareResult } from './contracts'

function share(_items: ShareItem[]): Promise<ShareResult> {
  return Promise.reject(missingNativeBuild('Share.share'))
}

export const Share = Object.freeze({ share })
