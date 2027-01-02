import { BrowserBlockedError, oneError } from '../errors'
import { Linking } from '../linking.desktop'
import {
  assertAuthOptions,
  assertBrowserUrl,
  assertOpenOptions,
  assertRedirectUrl,
} from './validate'
import type { Browser as BrowserApi } from './index.ts'
import type { BrowserAuthSessionResult } from './types'

const donePage =
  '<!doctype html><meta name="color-scheme" content="light dark"><title>You can close this tab</title><p style="font:16px system-ui;text-align:center;margin-top:20vh">You can close this tab.'

let finishSession: ((result: BrowserAuthSessionResult) => void) | undefined

function assertPage(url: string, verb: string) {
  const protocol = URL.canParse(url) ? new URL(url).protocol : ''
  if (protocol !== 'http:' && protocol !== 'https:')
    throw oneError('E_BROWSER_URL', `${verb}: requires an HTTP or HTTPS URL.`)
}

function openPage(url: string, code: 'E_BROWSER_OPEN' | 'E_BROWSER_START', verb: string) {
  return Linking.open(url).catch((cause: unknown) => {
    throw oneError(code, `${verb}: the default browser did not open.`, { cause })
  })
}

function localRedirect(redirectUrl: string | null | undefined) {
  const redirect =
    redirectUrl && URL.canParse(redirectUrl) ? new URL(redirectUrl) : undefined
  if (
    redirect?.protocol !== 'http:' ||
    !Number(redirect.port) ||
    !['127.0.0.1', '[::1]', 'localhost'].includes(redirect.hostname)
  )
    throw oneError(
      'E_BROWSER_START',
      'Browser.openAuthSession: on Linux the redirect must be a local address with a port, such as http://127.0.0.1:53170/callback.',
    )
  return redirect
}

export const Browser: typeof BrowserApi = Object.freeze<typeof BrowserApi>({
  BlockedError: BrowserBlockedError,
  async open(url, options = {}) {
    assertBrowserUrl(url, 'Browser.open')
    assertOpenOptions(options, 'Browser.open')
    assertPage(url, 'Browser.open')
    await openPage(url, 'E_BROWSER_OPEN', 'Browser.open')
    return { type: 'opened' }
  },
  async dismiss() {
    return { type: 'dismiss' }
  },
  async openAuthSession(url, redirectUrl, options = {}) {
    assertBrowserUrl(url, 'Browser.openAuthSession')
    assertRedirectUrl(redirectUrl, 'Browser.openAuthSession')
    assertAuthOptions(options, 'Browser.openAuthSession')
    assertPage(url, 'Browser.openAuthSession')
    const redirect = localRedirect(redirectUrl)
    if (finishSession) return { type: 'locked' }
    const { promise, resolve, reject } = Promise.withResolvers<BrowserAuthSessionResult>()
    let server: ReturnType<typeof Bun.serve>
    try {
      server = Bun.serve({
        hostname: redirect.hostname.replace(/[[\]]/g, ''),
        port: Number(redirect.port),
        fetch(request) {
          const { pathname, search } = new URL(request.url)
          if (request.method !== 'GET' || pathname !== redirect.pathname)
            return new Response(null, { status: 404 })
          resolve({ type: 'success', url: redirect.origin + pathname + search })
          return new Response(donePage, {
            headers: { 'content-type': 'text/html; charset=utf-8', connection: 'close' },
          })
        },
      })
    } catch (cause) {
      throw oneError(
        'E_BROWSER_START',
        `Browser.openAuthSession: could not listen on ${redirect.host}.`,
        { cause },
      )
    }
    finishSession = resolve
    openPage(url, 'E_BROWSER_START', 'Browser.openAuthSession').catch(reject)
    try {
      return await promise
    } finally {
      finishSession = undefined
      void server.stop()
    }
  },
  dismissAuthSession() {
    finishSession?.({ type: 'dismiss' })
  },
  async warmup() {
    return false
  },
  async mayLaunchUrl(url) {
    assertBrowserUrl(url, 'Browser.mayLaunchUrl')
    return false
  },
})
