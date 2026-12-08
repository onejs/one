import { rethrowNativeError } from '../nativeError'
import { shareNative as native } from './backend'
import type { ShareItem, ShareResult } from './contracts'

export type { ShareItem, ShareItemType, ShareResult } from './contracts'

function share(items: ShareItem[]): Promise<ShareResult> {
  return native().share(items).catch(rethrowNativeError)
}

export const Share = Object.freeze({ share })
