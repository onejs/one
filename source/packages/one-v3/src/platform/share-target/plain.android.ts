import { callAndroidService } from '../androidService'
import type {
  NativeShareTargetDraft,
  NativeShareTargetItem,
  ShareTargetDraft,
  ShareTargetItem,
} from './types'

export type { ShareTargetDraft, ShareTargetItem, ShareTargetSharedFile } from './types'

function shareItem({ text, url, file }: NativeShareTargetItem): ShareTargetItem {
  if (text !== undefined) return { kind: 'text', text }
  if (url !== undefined) return { kind: 'url', url }
  if (file !== undefined) return { kind: 'file', file }
  throw new Error('ShareTarget.getDrafts received an unknown item')
}

// android keeps shares in the app itself, so the app group names nothing there
export const ShareTarget = Object.freeze({
  async getDrafts(_appGroup: string): Promise<ShareTargetDraft[]> {
    const drafts = await callAndroidService<NativeShareTargetDraft[]>(
      'ShareTarget',
      'getDrafts',
    )
    return drafts.map(({ destinationId, pendingDelivery, items, ...draft }) => ({
      ...draft,
      destinationId: destinationId ?? null,
      pendingDelivery: pendingDelivery ?? null,
      items: items.map(shareItem),
    }))
  },
  discardDraft: (_appGroup: string, submissionId: string): Promise<void> =>
    callAndroidService('ShareTarget', 'discardDraft', { submissionId }),
})
