import { buildCoreAppRelease, bundleReleaseAot } from '@one/native-engine/bundle-app'
import { generateNativeApp } from '../../../one-v3/src/build/iosApp'
import type { CompilerPlugin } from '@one/bundler'

export async function bundleDesktopApp({
  platform,
  root,
  output,
  routes,
  reactNative,
  plugins,
  dependencyRoot,
}: {
  platform: 'linux' | 'windows'
  root: string
  output: string
  routes?: string
  reactNative?: boolean
  plugins?: CompilerPlugin[]
  dependencyRoot?: string
}) {
  const app = await generateNativeApp(root, output, {
    platform,
    routerRoot: routes,
    reactNative: platform === 'windows' ? false : reactNative,
  })
  const { aot } = await buildCoreAppRelease({
    root,
    plugins,
    entry: app.entry,
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    output,
    bun: process.execPath,
    platform,
    dependencyRoot,
  })
  const code = await bundleReleaseAot(aot, 'esm')
  return { code, nativeApp: app.options.native ? app.options.native.app : undefined }
}
