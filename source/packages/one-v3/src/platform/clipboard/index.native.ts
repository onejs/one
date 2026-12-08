import { clipboardNative } from './backend'
import { createNativeClipboard } from './nativeClipboard'

export type * from './types'

export const Clipboard = createNativeClipboard(clipboardNative)
