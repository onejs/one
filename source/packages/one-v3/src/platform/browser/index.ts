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
function blocked(verb: string): Error {
  return Object.assign(
    new Error(`${verb}: the browser blocked the popup. Open it from a user gesture.`),
    { code: 'E_BROWSER_BLOCKED' },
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
    throw Object.assign(new Error('Browser.open: requires an HTTP or HTTPS URL.'), {
      code: 'E_BROWSER_URL',
    })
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
  open,
  dismiss,
  openAuthSession,
  dismissAuthSession,
  warmup,
  mayLaunchUrl,
})
