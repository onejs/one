declare global {
  var __oneServerURL: string | undefined
}

export interface NativeApplicationContext {
  serverURL: string
}

let active: NativeApplicationContext | undefined

export function setNativeApplicationContext({ serverURL }: NativeApplicationContext) {
  if (active) throw new Error('A native application context is already active')
  const url = new URL(serverURL)
  if (url.protocol !== 'http:' && url.protocol !== 'https:')
    throw new Error('Native application serverURL must use HTTP or HTTPS')
  if (url.search || url.hash)
    throw new Error('Native application serverURL must not contain a query or fragment')
  const context = { serverURL: url.href.replace(/\/+$/, '') }
  active = context
  globalThis.__oneServerURL = context.serverURL
  return () => {
    if (active === context) {
      active = undefined
      globalThis.__oneServerURL = undefined
    }
  }
}

export function getURL() {
  return (
    globalThis.__oneServerURL ??
    process.env.ONE_SERVER_URL ??
    'http://one-server.example.com'
  ).replace(/\/+$/, '')
}
