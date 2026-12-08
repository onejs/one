import { loaderRequestPath } from '@one/route-manifest/loaders'
import { getURL } from './nativeContext'
import type { LoaderTransport } from './loaderStore'

export async function fetchNativeLoader(
  path: string,
  signal?: AbortSignal,
): Promise<unknown> {
  const response = await fetch(path, { signal, credentials: 'include' })
  if (!response.ok)
    throw new Error(`Loader request failed with status ${response.status}`)
  const exports: { loader?: () => unknown } = {}
  new Function('exports', await response.text())(exports)
  if (typeof exports.loader !== 'function')
    throw new Error(`Missing loader export in ${path}`)
  return exports.loader()
}

export function nativeLoaderURL(pathname: string, search?: string, refetch?: number) {
  return (
    getURL() +
    loaderRequestPath({
      pathname,
      search,
      cacheKey: process.env.ONE_CACHE_KEY ?? '0',
      development: process.env.NODE_ENV === 'development',
      native: true,
      refetch,
    })
  )
}

export const nativeLoaderTransport: LoaderTransport = (location, refetch) =>
  fetchNativeLoader(
    nativeLoaderURL(
      location.pathname,
      location.match?.route.mode === 'ssr' ? location.search : undefined,
      refetch,
    ),
  )
