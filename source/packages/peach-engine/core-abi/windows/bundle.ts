import { mkdirSync, writeFileSync } from 'node:fs'
import { parseArgs } from 'node:util'
import { join, resolve } from '@one/bundler/host-paths'
import { buildCoreAppRelease } from '@one/native-engine/bundle-app'
import { generateWindowsApp } from '../../../one-v3/src/build/iosApp'
import { nativeBundleOptions } from '../native/bundle-options'
import type { CompilerPlugin } from '@one/bundler'

export async function bundleWindowsApp({
  root,
  output,
  routes,
  plugins,
  dependencyRoot,
}: {
  root: string
  output: string
  routes?: string
  plugins?: CompilerPlugin[]
  dependencyRoot?: string
}) {
  const app = await generateWindowsApp(root, output, routes)
  const { code } = await buildCoreAppRelease({
    root,
    plugins,
    entry: app.entry,
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    output,
    bun: process.execPath,
    platform: 'windows',
    dependencyRoot,
  })
  return { code, nativeApp: app.options.native ? app.options.native.app : undefined }
}

if (import.meta.main) {
  const { values } = parseArgs({
    options: {
      project: { type: 'string' },
      config: { type: 'string' },
      routes: { type: 'string' },
      out: { type: 'string' },
    },
  })
  if (!values.project || !values.routes || !values.out)
    throw new Error(
      'usage: bundle.ts --project <directory> --routes <directory> --out <directory>',
    )
  const config = await nativeBundleOptions(values.config, resolve(values.project))
  const output = resolve(values.out)
  mkdirSync(output, { recursive: true })
  const { code } = await bundleWindowsApp({
    root: config.projectRoot,
    output,
    routes: values.routes,
    plugins: config.plugins,
  })
  writeFileSync(join(output, 'app.js'), code)
}
