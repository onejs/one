import { useSyncExternalStore } from 'react'
import { createRouterRuntime, Root, type RootProps } from '../router/routeContext'
import type { HeadlessHost, mountHeadless } from './headlessRuntime'

export type HeadlessStyles = {
  contents: Record<string, string>
  global: readonly string[]
  byRoute: Record<string, string[]>
}

export async function headlessPage(
  mount: typeof mountHeadless,
  options: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'>,
  setup: (() => Promise<unknown>) | undefined,
  host: HeadlessHost,
  styles: HeadlessStyles,
) {
  return mount(host, async () => {
    await setup?.()
    const path = host.options.path ?? '/'
    const runtime = createRouterRuntime({ ...options, path, isClient: true })
    const location = runtime.navigation.entry().location
    const redirect = await runtime.preload(location)
    if (redirect) await runtime.navigation.replace(redirect)
    function Page() {
      const { navigation } = runtime
      useSyncExternalStore(navigation.subscribe, navigation.getSnapshot)
      const route = navigation.entry().location.match?.route
      const files = route ? [...route.layouts.map(({ file }) => file), route.file] : []
      const sheets = new Set([
        ...styles.global,
        ...files.flatMap((file) => styles.byRoute[file] ?? []),
      ])
      return (
        <html>
          <head>
            {[...sheets].map((path) => (
              <style key={path}>{styles.contents[path]}</style>
            ))}
          </head>
          <body>
            <Root {...options} runtime={runtime} isClient />
          </body>
        </html>
      )
    }
    return <Page />
  })
}
