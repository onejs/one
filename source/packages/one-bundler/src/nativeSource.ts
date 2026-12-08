import { renderKotlinSourceModule } from './kotlinSourceModule'
import { renderSwiftPackageModule } from './swiftSourceModule'
import type { CompilerPlugin } from './types'

export function nativeSource(
  root: string,
  androidViewHost?: string,
  standaloneAndroidSources?: ReadonlySet<string>,
  linkedSwiftRoutes = false,
): CompilerPlugin {
  return {
    name: 'one:native-source',
    load: {
      filter: /\.(?:swift|kt)$/,
      run(id, environment) {
        const standaloneAndroid =
          environment.platform === 'android' && standaloneAndroidSources !== undefined
        if (
          id.endsWith('.kt') &&
          standaloneAndroid &&
          !standaloneAndroidSources.has(id)
        ) {
          throw new Error(`[one] list ${id} in native.androidModules.sources`)
        }
        const { code, watchFiles } = id.endsWith('.kt')
          ? renderKotlinSourceModule(
              id,
              environment.platform,
              root,
              androidViewHost,
              standaloneAndroid,
            )
          : renderSwiftPackageModule(id, environment.platform, root, linkedSwiftRoutes)
        return { contents: code, loader: 'js', watchFiles }
      },
    },
  }
}
