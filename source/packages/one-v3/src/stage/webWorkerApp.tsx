import { createRouterRuntime, Root, type RootProps } from '../router/routeContext'

export function stageWebApp(
  options: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'>,
) {
  const path = new URL(globalThis.location.href).searchParams.get('path') ?? '/'
  const runtime = createRouterRuntime({ ...options, path, isClient: true })
  return <Root {...options} runtime={runtime} isClient />
}
