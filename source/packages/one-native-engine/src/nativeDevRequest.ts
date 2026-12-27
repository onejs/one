import { basename } from 'node:path'
import type { NativeBundle, Revision } from './types'

export const deferredRoutePath = '/__one/route.js'
// the hosted app compiled with every route and no dev server, for `peach build`
export const peachReleasePath = '/native.release'
export const deferredRouteNativeRevisionParam = 'nativeRevision'
export const nativeSwiftInputsParam = 'swiftInputs'

export async function serveDeferredRoute(
  query: URLSearchParams,
  bundle: (
    id: string,
    epoch: string | null,
    sequence: string | null,
    installed: string | null,
  ) => Promise<NativeBundle | { stale: Revision } | undefined>,
  headers: Record<string, string> = { 'cache-control': 'no-store' },
) {
  const id = query.get('id')
  const route =
    id &&
    (await bundle(id, query.get('epoch'), query.get('sequence'), query.get('installed')))
  if (!route) return new Response(null, { status: 404, headers })
  if ('stale' in route) {
    return new Response(null, {
      status: 409,
      headers: {
        ...headers,
        'one-dev-epoch': route.stale.epoch,
        'one-dev-sequence': String(route.stale.sequence),
      },
    })
  }
  return new Response(route.code, {
    headers: { ...headers, 'content-type': 'text/javascript' },
  })
}

export function isSameOriginDevRequest(request: Request) {
  const origin = request.headers.get('origin')
  const site = request.headers.get('sec-fetch-site')
  if (origin !== null && origin !== new URL(request.url).origin) return false
  if (site !== null && site !== 'same-origin') return false
  return true
}

export type NativeSocketData = {
  kind: 'native'
  epoch: string | null
  sequence: string | null
  peach: 'ios' | 'android' | false
}

export function nativeDevStatus(root: string, projectName?: string) {
  return Response.json(
    {
      status: 'packager-status:running',
      oneNativeBundlePath: '/native.bundle?host=peach',
      projectName: projectName || basename(root),
    },
    {
      headers: {
        'cache-control': 'no-store',
        // metro's name for it, so a simulator need not look up this process's folder
        'x-react-native-project-root': encodeURI(root),
      },
    },
  )
}

// requests a native app or the hosted preview makes to its development server. a server
// that also serves the web app starts the native routes on the first of these.
export function isNativeDevRequest({ pathname, searchParams }: URL) {
  return (
    pathname.startsWith('/native.') ||
    pathname.startsWith('/_one/dom/') ||
    searchParams.get('host') === 'peach'
  )
}
