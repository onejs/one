type OpenURL = (url: string, reset?: boolean) => void

const listeners = new Set<OpenURL>()
const pending = new Map<number, (opened: boolean) => void>()
let nextId = 0

declare global {
  function __peachCall(op: 'initialAppleURL'): string | null
  function __peachCall(op: 'openAppleURL', request: number, url: string): void
  function __peachCall(op: 'openAppleSettings', request: number): void
  var peachAppleURLReceived: OpenURL
  var peachAppleURLResult: (request: number, opened: boolean) => void
}

globalThis.peachAppleURLReceived = (url, reset) => {
  for (const listener of [...listeners]) listener(url, reset)
}

globalThis.peachAppleURLResult = (request, opened) => {
  const finish = pending.get(request)
  pending.delete(request)
  finish?.(opened)
}

function openRequest(launch: (id: number) => void, failure: string): Promise<void> {
  return new Promise((resolve, reject) => {
    const id = ++nextId
    pending.set(id, (opened) => {
      if (opened) resolve()
      else reject(new Error(failure))
    })
    launch(id)
  })
}

export const appleLinkingIOS = {
  async initialURL() {
    return __peachCall('initialAppleURL')
  },
  open(href: string) {
    return openRequest(
      (id) => __peachCall('openAppleURL', id, href),
      `Unable to open URL: ${href}`,
    )
  },
  openSettings() {
    return openRequest(
      (id) => __peachCall('openAppleSettings', id),
      'Unable to open Settings',
    )
  },
  subscribe(receive: OpenURL) {
    listeners.add(receive)
    return () => {
      listeners.delete(receive)
    }
  },
}
