import { BrowserBlockedError } from '../errors'
import { Linking } from '../linking.macos'
import { unavailableOnMac } from '../nativeError'
import { assertBrowserUrl, assertOpenOptions } from './validate'
import type { Browser as BrowserApi } from './index.ts'

export const Browser: typeof BrowserApi = Object.freeze<typeof BrowserApi>({
  BlockedError: BrowserBlockedError,
  async open(url, options = {}) {
    assertBrowserUrl(url, 'Browser.open')
    assertOpenOptions(options, 'Browser.open')
    await Linking.open(url)
    return { type: 'opened' }
  },
  async dismiss() {
    throw unavailableOnMac('Browser.dismiss')
  },
  async openAuthSession() {
    throw unavailableOnMac('Browser.openAuthSession')
  },
  dismissAuthSession() {
    throw unavailableOnMac('Browser.dismissAuthSession')
  },
  async warmup() {
    return false
  },
  async mayLaunchUrl(url) {
    assertBrowserUrl(url, 'Browser.mayLaunchUrl')
    return false
  },
})
