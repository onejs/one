import { AsyncLocalStorage } from 'node:async_hooks'

type RequestScope = {
  headers?: Headers
  clientData?: Map<string, unknown>
}

declare global {
  var __oneRequestScope__:
    | import('node:async_hooks').AsyncLocalStorage<RequestScope>
    | undefined
  var __oneLoaderDependencies__:
    | import('node:async_hooks').AsyncLocalStorage<(path: string) => void>
    | undefined
}

const requestScope = (globalThis.__oneRequestScope__ ??=
  new AsyncLocalStorage<RequestScope>())
const loaderDependencies = (globalThis.__oneLoaderDependencies__ ??=
  new AsyncLocalStorage<(path: string) => void>())

export function setServerData(key: string, value: unknown) {
  const scope = requestScope.getStore()
  if (!scope) throw new Error('setServerData requires an active One request')
  const data = (scope.clientData ??= new Map())
  data.set(key, value)
}

export function readServerData() {
  const data = requestScope.getStore()?.clientData
  if (data?.size) return Object.fromEntries(data)
}

export function watchFile(path: string) {
  loaderDependencies.getStore()?.(path)
}

export function trackLoaderDependencies<T>(
  register: (path: string) => void,
  run: () => T,
) {
  return loaderDependencies.run(register, run)
}

export function setResponseHeaders(update: (headers: Headers) => void) {
  const scope = requestScope.getStore()
  if (!scope) throw new Error('setResponseHeaders requires an active One request')
  update((scope.headers ??= new Headers()))
}

export function runWithRequestContext(
  run: () => Promise<Response | null>,
): Promise<Response | null> {
  const scope: RequestScope = {}
  return requestScope.run(scope, async () =>
    appendResponseHeaders(await run(), scope.headers),
  )
}

export function runWithResponseHeaders<T>(run: (headers: Headers) => T): T {
  const headers = new Headers()
  return requestScope.run({ headers }, () => run(headers))
}

export function appendResponseHeaders(response: Response | null, headers?: Headers) {
  if (!response || !headers || headers.keys().next().done) return response
  const merged = new Headers(response.headers)
  for (const [key, value] of headers) {
    if (key !== 'set-cookie') merged.set(key, value)
  }
  for (const cookie of headers.getSetCookie()) merged.append('set-cookie', cookie)
  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers: merged,
  })
}
