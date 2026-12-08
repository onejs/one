import type { OpenShareContent } from './types'

export type { OpenShareContent } from './types'

// web entry: sharing uses the browser's share sheet, as react-native-web's Share did.
export function openShare({ title, message, url }: OpenShareContent): Promise<void> {
  if (!navigator.share) {
    return Promise.reject(new Error('openShare: this browser has no share sheet'))
  }
  return navigator.share({ title, text: message, url })
}

export const Open = Object.freeze({ openShare })
