import { copyFile, mkdir, readFile, realpath } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { installedRuntimeDirectory } from '@one/native-engine/native-release'
import { bundleDesktopApp } from './bundle'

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

  return bundleDesktopApp({
    platform,
    root,
    output: resolve(root, out, platform),
    dependencyRoot: await realpath(toolDirectory),
    async install(staged) {
      for (const path of files) {
        const file = join(staged, path)
        await mkdir(dirname(file), { recursive: true })
        await copyFile(join(directory, path), file)
      }
    },
  })
}
