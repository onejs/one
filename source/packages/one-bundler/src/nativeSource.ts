import { renderKotlinSourceModule } from './kotlinSourceModule'
import { renderSwiftPackageModule } from './swiftSourceModule'
import type { CompilerPlugin } from './types'

export function nativeSource(
  root: string,
  androidViewHost?: string,
  standaloneAndroid = false,
  linkedSwiftRoutes = false,
): CompilerPlugin {
  return {
    name: 'one:native-source',
    load: {
      filter: /\.(?:swift|kt)$/,
      run(id, environment) {
        const isStandaloneAndroid =
          environment.platform === 'android' && standaloneAndroid
        const { code, watchFiles } = id.endsWith('.kt')
          ? renderKotlinSourceModule(
              id,
              environment.platform,
              root,
              androidViewHost,
              isStandaloneAndroid,
            )
          : renderSwiftPackageModule(id, environment.platform, root, linkedSwiftRoutes)
        return { contents: code, loader: 'js', watchFiles }
      },
    },
  }
}
