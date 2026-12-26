import { mkdir, writeFile } from 'node:fs/promises'
import { join } from 'node:path'
import { stageBuild } from '@one/bundler/host-files'
import { buildCoreAppRelease, bundleReleaseAot } from '@one/native-engine/bundle-app'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import { generateNativeApp } from '../../../one-v3/src/build/iosApp'
import type { CompilerPlugin } from '@one/bundler'

const quote = (value: string) => `'${value.replaceAll("'", `'\\''`)}'`

export async function bundleDesktopApp({
  platform,
  root,
  output,
  routes,
  reactNative,
  plugins,
  dependencyRoot,
  install,
}: {
  platform: 'linux' | 'windows'
  root: string
  output: string
  routes?: string
  reactNative?: boolean
  plugins?: CompilerPlugin[]
  dependencyRoot?: string
  install?: (staged: string) => Promise<void>
}) {
  const mode = install && platform === 'windows' ? 'replace' : 'merge-root'
  return stageBuild(output, mode, async (staged, work) => {
    // checkout builds reuse their bundle cache beside the host.
    const build = install ? work : output
    const app = await generateNativeApp(root, build, {
      platform,
      routerRoot: routes,
      reactNative: platform === 'windows' ? false : reactNative,
    })
    const assets = new Map<string, Uint8Array>()
    const { aot } = await buildCoreAppRelease(
      {
        root,
        plugins,
        entry: app.entry,
        routerRoot: app.routerRoot,
        oneOptions: app.options,
        output: build,
        bun: process.execPath,
        platform,
        dependencyRoot,
      },
      assets,
    )
    const code = await bundleReleaseAot(aot, 'esm')
    await install?.(staged)
    writeNativeAssets(staged, assets)
    // an empty directory replaces assets removed since the previous build.
    if (!assets.size && mode === 'merge-root')
      await mkdir(join(staged, 'one-native-assets'), { recursive: true })
    const manifest = app.options.native ? app.options.native.app : undefined
    const name = manifest?.displayName ?? manifest?.name ?? 'One'
    if (platform === 'windows') {
      await writeFile(join(staged, 'app.json'), JSON.stringify({ name }))
    } else if (install) {
      await writeFile(
        join(staged, 'run'),
        `#!/bin/sh
exec "$(dirname "$(readlink -f "$0")")/one-linux-host" ${quote(manifest?.ios?.bundleId ?? 'dev.one.App')} ${quote(name)}
`,
        { mode: 0o755 },
      )
    }
    await writeFile(join(staged, 'app.js'), code)
  })
}
