import { Clipboard as shared } from './shared'
import {
  assertGetStringOptions,
  assertSetStringOptions,
  assertSetStringText,
} from './validate'
import type { ClipboardGetStringOptions, ClipboardSetStringOptions } from './types'

export type * from './types'

declare global {
  function __peachCall(op: 'readLinuxClipboard'): Promise<string>
  function __peachCall(op: 'writeLinuxClipboard', value: string): boolean
}

export const Clipboard = Object.freeze({
  ...shared,
  getString(options?: ClipboardGetStringOptions) {
    assertGetStringOptions(options, 'getString')
    return __peachCall('readLinuxClipboard')
  },
  async setString(value: string, options?: ClipboardSetStringOptions) {
    assertSetStringText(value)
    assertSetStringOptions(options, 'setString')
    return __peachCall('writeLinuxClipboard', value)
  },
  async hasString() {
    return Boolean(await __peachCall('readLinuxClipboard'))
  },
})
