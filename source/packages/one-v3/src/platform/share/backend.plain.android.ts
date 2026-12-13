import { callAndroidService } from '../androidService'
import type { ShareItem, ShareResult } from './contracts'

const backend = {
  share: (items: ShareItem[]) =>
    callAndroidService<ShareResult>('Share', 'share', { items }),
}

export function shareNative() {
  return backend
}
