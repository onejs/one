import { speechNative } from './backend.macos'
import { createNativeSpeech } from './createNativeSpeech'

export type * from './types'

export const Speech = createNativeSpeech(speechNative)
