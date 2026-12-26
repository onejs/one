import { existsSync } from 'node:fs'
import { copyFile, mkdir, mkdtemp, readFile, realpath, writeFile } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { removeRetrying, renameRetrying } from '@one/bundler/host-files'
import { findProjectModule } from '@one/bundler/module-resolver'
import { requireWindowsReleaseHost } from '@one/native-engine/native-hosts'
import { bundleDesktopApp } from '../desktop/bundle'
import {
  verifyWindowsRuntime,
  windowsHostExecutable,
  windowsRuntimePackage,
} from './runtime'

export async function buildInstalledWindowsApp(toolDirectory: string, args: string[]) {
  requireWindowsReleaseHost()
  const { values } = parseArgs({
    args,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
    },
  })
  const root = process.cwd()
  const manifest = values.runtime
    ? resolve(values.runtime, 'runtime.json')
    : findProjectModule(root, windowsRuntimePackage + '/runtime.json')
  if (!manifest) throw new Error('This One release is missing the Windows runtime')
  const runtime = dirname(manifest)
  const abi = (await readFile(join(toolDirectory, 'core-abi-version'), 'utf8')).trim()
  const { files } = await verifyWindowsRuntime(runtime, abi)

  process.env.NODE_ENV = 'production'
  process.env.ONE_PLATFORM = 'windows'
  const output = resolve(values.out, 'windows')
  await mkdir(dirname(output), { recursive: true })
  const work = await mkdtemp(join(dirname(output), '.windows-build-'))
  const deploy = join(work, 'deploy')
  const previous = join(work, 'previous')
  let published = false
  try {
    const { code, nativeApp } = await bundleDesktopApp({
      platform: 'windows',
      root,
      output: work,
      dependencyRoot: await realpath(toolDirectory),
    })
    for (const path of files) {
      const file = join(deploy, path)
      await mkdir(dirname(file), { recursive: true })
      await copyFile(join(runtime, path), file)
    }
    await writeFile(join(deploy, 'app.js'), code)
    const name = nativeApp?.displayName ?? nativeApp?.name ?? 'One'
    await writeFile(join(deploy, 'app.json'), JSON.stringify({ name }))
    if (existsSync(output)) await renameRetrying(output, previous)
    await renameRetrying(deploy, output)
    published = true
  } finally {
    if (!published && existsSync(previous)) await renameRetrying(previous, output)
    await removeRetrying(work, { recursive: true, force: true })
  }
  return join(output, windowsHostExecutable)
}
