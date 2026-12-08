import { Platform, Share } from 'react-native'
import type { OpenShareContent } from './types'

export type { OpenShareContent } from './types'

// native entry: react native's own Share module, so the os presents its share sheet.
export async function openShare({
  title,
  message,
  url,
}: OpenShareContent): Promise<void> {
  // ios shares a url beside the message; android's share intent carries text
  // only, so the url rides in the message there.
  if (url != null && Platform.OS === 'ios') {
    await Share.share({ title, message, url })
    return
  }
  const text = [message, url].filter(Boolean).join(' ')
  if (!text) throw new Error('openShare: pass a message or a url')
  await Share.share({ title, message: text })
}

export const Open = Object.freeze({ openShare })
