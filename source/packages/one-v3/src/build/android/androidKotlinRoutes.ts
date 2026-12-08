import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import { nativeSourceContract } from '@one/bundler/native-source-contract'
import { loadProjectRoutes, type OneProjectOptions } from '@one/bundler/project-options'

export async function androidKotlinSourceFiles(root: string, options: OneProjectOptions) {
  const routes = await loadProjectRoutes(root, options)
  const { paths } = routes.scan({
    platform: 'android',
    native: true,
    ignored: options.router?.ignoredRouteFiles,
  })
  return paths
    .filter((file) => file.endsWith('.kt'))
    .map((file) => resolve(routes.directory, file))
}

export function androidKotlinRouteSource(file: string) {
  const contract = nativeSourceContract(file, readFileSync(file, 'utf8'))
  if (contract.views.length !== 1) {
    throw new Error(
      `${file}: an Android native route must export one public @Composable view`,
    )
  }
  if (/(?:^|\/)(?:_layout|_middleware|\+html)\.kt$|\+api\.kt$/.test(file)) {
    throw new Error(`${file}: Android Kotlin native routes currently support pages`)
  }
  const [view] = contract.views
  const acceptsNavigation = view.props.some(
    (prop) => prop.name === 'onNavigate' && prop.callback,
  )
  const params = frameworkFile('packages/one-v3/src/router/hooks.ts')
  const navigation = frameworkFile('packages/one-v3/src/router/nativeRouteNavigation.ts')
  return `import { ${view.name} as NativePage } from ${JSON.stringify(file)}
import { useParams } from ${JSON.stringify(params)}
${acceptsNavigation ? `import { navigateNativeRoute } from ${JSON.stringify(navigation)}\n` : ''}
export default function KotlinRoute() {
  const params = useParams()
  return <NativePage {...params}${view.props.some((prop) => prop.name === 'params') ? ' params={params}' : ''}${acceptsNavigation ? ' onNavigate={navigateNativeRoute}' : ''} style={{ flex: 1 }} />
}
`
}
