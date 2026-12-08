import type { InitialRouteData } from '@one/route-manifest/loaders'

type InitialLoaderPayload = Pick<
  InitialRouteData,
  'loaderData' | 'loaderProps' | 'loaderServerData'
>

let resolver: ((payload: InitialLoaderPayload) => unknown) | undefined
let resolution: Promise<unknown> | undefined

export function onClientLoaderResolve(
  callback: (payload: InitialLoaderPayload) => unknown,
) {
  if (resolution)
    throw new Error(
      'Register onClientLoaderResolve in the root layout before the first render',
    )
  resolver = callback
}

export function resolveClientLoader(data: InitialLoaderPayload = {}) {
  return (resolution ??= Promise.resolve().then(() => resolver?.(data)))
}
