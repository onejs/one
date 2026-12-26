import { copyFile, mkdir, readFile, realpath, writeFile } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { stageBuild } from '@one/bundler/host-files'
import { installedRuntimeDirectory } from '@one/native-engine/native-release'
import { bundleDesktopApp } from './bundle'

const quote = (value: string) => `'${value.replaceAll("'", `'\\''`)}'`

export async function buildInstalledDesktopApp(
  toolDirectory: string,
  {
    platform,
    root,
    out,
    runtime,
    verify,
  }: {
    platform: 'linux' | 'windows'
    root: string
    out: string
    runtime?: string
    verify: (
      directory: string,
      abi: string,
    ) => readonly string[] | Promise<readonly string[]>
  },
) {
  const directory = await installedRuntimeDirectory(root, platform, runtime)
  const abi = (await readFile(join(toolDirectory, 'core-abi-version'), 'utf8')).trim()
  const files = await verify(directory, abi)

  const output = resolve(root, out, platform)
  return stageBuild(
    output,
    platform === 'windows' ? 'replace' : 'merge',
    async (staged, work) => {
      const { code, nativeApp } = await bundleDesktopApp({
        platform,
        root,
        output: work,
        dependencyRoot: await realpath(toolDirectory),
      })
      for (const path of files) {
        const file = join(staged, path)
        await mkdir(dirname(file), { recursive: true })
        await copyFile(join(directory, path), file)
      }
      await writeFile(join(staged, 'app.js'), code)
      const name = nativeApp?.displayName ?? nativeApp?.name ?? 'One'
      if (platform === 'windows')
        return writeFile(join(staged, 'app.json'), JSON.stringify({ name }))
      await writeFile(
        join(staged, 'run'),
        `#!/bin/sh
exec "$(dirname "$(readlink -f "$0")")/one-linux-host" ${quote(nativeApp?.ios?.bundleId ?? 'dev.one.App')} ${quote(name)}
`,
        { mode: 0o755 },
      )
    },
  )
}
