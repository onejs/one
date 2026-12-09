import { createRouterRuntime, Root, type RootProps } from '../router/routeContext'

export function stageWebApp(
  options: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'>,
) {
  // startStagePage names the worker after the page's route
  const name: unknown = Reflect.get(globalThis, 'name')
  const path = typeof name === 'string' && name ? name : '/'
  const runtime = createRouterRuntime({ ...options, path, isClient: true })
  return <Root {...options} runtime={runtime} isClient />
}
