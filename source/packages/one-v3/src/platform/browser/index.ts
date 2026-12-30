import { BrowserBlockedError, type OneError, oneError } from '../errors'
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

export type {
  BrowserAuthSessionOptions,
  BrowserAuthSessionResult,
  BrowserOpenOptions,
  BrowserPresentationStyle,
  BrowserRedirectResult,
  BrowserResult,
  BrowserResultType,
} from './types'

// web entry. same signatures as the native entry: the published
// declarations are built from this file and serve both platforms.
function blocked(verb: string): OneError {
  return oneError(
    'E_BROWSER_BLOCKED',
    `${verb}: the browser blocked the popup. Open it from a user gesture.`,
  )
}

function open(url: string, options: BrowserOpenOptions = {}): Promise<BrowserResult> {
  assertBrowserUrl(url, 'Browser.open')
  assertOpenOptions(options, 'Browser.open')
  return openPage(url)
}

async function openPage(url: string): Promise<BrowserResult> {
  if (typeof window === 'undefined') return { type: 'opened' }
  let destination: URL | null
  try {
    destination = new URL(url, window.document.baseURI)
  } catch {
    destination = null
  }
  if (
    !destination ||
    (destination.protocol !== 'http:' && destination.protocol !== 'https:')
  )
    throw oneError('E_BROWSER_URL', 'Browser.open: requires an HTTP or HTTPS URL.')
  const opened = window.open(destination.href, '_blank')
  if (!opened) throw blocked('Browser.open')
  opened.opener = null
  return { type: 'opened' }
}

async function dismiss(): Promise<BrowserResult> {
  return { type: 'dismiss' }
}

function openAuthSession(
  url: string,
  redirectUrl?: string | null,
  options: BrowserAuthSessionOptions = {},
): Promise<BrowserAuthSessionResult> {
  assertBrowserUrl(url, 'Browser.openAuthSession')
  assertRedirectUrl(redirectUrl, 'Browser.openAuthSession')
  assertAuthOptions(options, 'Browser.openAuthSession')
  return Promise.reject(
    new Error('Browser.openAuthSession needs an iOS or Android build'),
  )
}

function dismissAuthSession(): void {}

function warmup(_browserPackage?: string): Promise<boolean> {
  return Promise.resolve(false)
}

function mayLaunchUrl(url: string, _browserPackage?: string): Promise<boolean> {
  assertBrowserUrl(url, 'Browser.mayLaunchUrl')
  return Promise.resolve(false)
}

export const Browser = Object.freeze({
  BlockedError: BrowserBlockedError,
  open,
  dismiss,
  openAuthSession,
  dismissAuthSession,
  warmup,
  mayLaunchUrl,
})
