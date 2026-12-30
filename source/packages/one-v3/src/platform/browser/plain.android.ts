import { callAndroidService } from '../androidService'
import { BrowserBlockedError } from '../errors'
import {
  assertAuthOptions,
  assertBrowserUrl,
  assertOpenOptions,
  assertRedirectUrl,
} from './validate'
import type {
  BrowserAuthSessionOptions,
  BrowserAuthSessionResult,
  BrowserOpenOptions,
  BrowserResult,
} from './types'

export type * from './types'

function open(url: string, options: BrowserOpenOptions = {}): Promise<BrowserResult> {
  assertBrowserUrl(url, 'Browser.open')
  assertOpenOptions(options, 'Browser.open')
  return callAndroidService('Browser', 'open', { ...options, url })
}

function openAuthSession(
  url: string,
  redirectUrl?: string | null,
  options: BrowserAuthSessionOptions = {},
): Promise<BrowserAuthSessionResult> {
  assertBrowserUrl(url, 'Browser.openAuthSession')
  assertRedirectUrl(redirectUrl, 'Browser.openAuthSession')
  assertAuthOptions(options, 'Browser.openAuthSession')
  return callAndroidService('Browser', 'openAuthSession', {
    ...options,
    url,
    redirectUrl,
  })
}

function mayLaunchUrl(url: string, browserPackage?: string): Promise<boolean> {
  assertBrowserUrl(url, 'Browser.mayLaunchUrl')
  return callAndroidService('Browser', 'mayLaunchUrl', { url, browserPackage })
}

export const Browser = Object.freeze({
  BlockedError: BrowserBlockedError,
  open,
  openAuthSession,
  mayLaunchUrl,
  dismiss: (): Promise<BrowserResult> => Promise.resolve({ type: 'dismiss' }),
  dismissAuthSession() {
    void callAndroidService('Browser', 'dismissAuthSession')
  },
  warmup: (browserPackage?: string): Promise<boolean> =>
    callAndroidService('Browser', 'warmup', { browserPackage }),
})
