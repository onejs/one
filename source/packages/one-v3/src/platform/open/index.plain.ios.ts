import { Share } from '../share/index.native'
import type { ShareItem } from '../share/contracts'
import type { OpenShareContent } from './types'

export type { OpenShareContent } from './types'

export async function openShare({ message, url }: OpenShareContent): Promise<void> {
  const items: ShareItem[] = []
  if (message) items.push({ type: 'text', value: message })
  if (url) items.push({ type: 'url', value: url })
  if (!items.length) throw new Error('openShare: pass a message or a url')
  await Share.share(items)
}

export const Open = Object.freeze({ openShare })
