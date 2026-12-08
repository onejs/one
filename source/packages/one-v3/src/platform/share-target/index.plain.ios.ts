import { rethrowNativeError } from '../nativeError'
import { createNativeService } from '../serviceDriver.plain.ios'
import type { OneShareTarget } from '../specs/OneShareTarget.nitro'
import type { NativeShareTargetItem, ShareTargetDraft, ShareTargetItem } from './types'

export type { ShareTargetDraft, ShareTargetItem, ShareTargetSharedFile } from './types'

let service: OneShareTarget | undefined

function native() {
  return (service ??= createNativeService<OneShareTarget>('OneShareTarget'))
}

function shareItem({ text, url, file }: NativeShareTargetItem): ShareTargetItem {
  if (text !== undefined) return { kind: 'text', text }
  if (url !== undefined) return { kind: 'url', url }
  if (file !== undefined) return { kind: 'file', file }
  throw new Error('ShareTarget.getDrafts received an unknown item')
}

export const ShareTarget = Object.freeze({
  async getDrafts(appGroup: string): Promise<ShareTargetDraft[]> {
    const drafts = await native().getDrafts(appGroup).catch(rethrowNativeError)
    return drafts.map(({ destinationId, pendingDelivery, items, ...draft }) => ({
      ...draft,
      destinationId: destinationId ?? null,
      pendingDelivery: pendingDelivery ?? null,
      items: items.map(shareItem),
    }))
  },
  async discardDraft(appGroup: string, submissionId: string): Promise<void> {
    return native().discardDraft(appGroup, submissionId).catch(rethrowNativeError)
  },
})
