import { buildCoreAppRelease } from '@one/native-engine/bundle-app'
import { generateLinuxApp } from '../../../one-v3/src/build/iosApp'
import type { CompilerPlugin } from '@one/bundler'

export async function bundleLinuxApp({
  root,
  output,
  routes,
  reactNative,
  plugins,
  dependencyRoot,
}: {
  root: string
  output: string
  routes?: string
  reactNative?: boolean
  plugins?: CompilerPlugin[]
  dependencyRoot?: string
}) {
  const app = await generateLinuxApp(root, output, routes, reactNative)
  const { code } = await buildCoreAppRelease({
    root,
    plugins,
    entry: app.entry,
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    output,
    bun: process.execPath,
    platform: 'linux',
    dependencyRoot,
  })
  return { code, nativeApp: app.options.native ? app.options.native.app : undefined }
}
