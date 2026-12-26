import {
  copyFile,
  mkdir,
  mkdtemp,
  readFile,
  realpath,
  rename,
  rm,
  writeFile,
} from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { findProjectModule } from '@one/bundler/module-resolver'
import { bundleDesktopApp } from '../desktop/bundle'
import {
  linuxArch,
  linuxRuntimeFiles,
  linuxRuntimePackageName,
  verifyLinuxRuntime,
} from './runtime'

const quote = (value: string) => `'${value.replaceAll("'", `'\\''`)}'`

export async function buildInstalledLinuxApp(
  toolDirectory: string,
  args = process.argv.slice(2),
) {
  if (process.platform !== 'linux')
    throw new Error('One Linux builds require a Linux host')
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    args,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
      project: { type: 'string', default: process.cwd() },
    },
  })
  if (positionals.length && (positionals.length !== 1 || positionals[0] !== 'linux'))
    throw new Error('usage: one-native linux [--runtime <directory>] [--out <directory>]')
  const root = resolve(values.project)
  const arch = linuxArch()
  const linuxRuntimePackage = linuxRuntimePackageName(arch)
  const manifest = values.runtime
    ? resolve(values.runtime, 'runtime.json')
    : findProjectModule(root, linuxRuntimePackage + '/runtime.json')
  if (!manifest) throw new Error('This One release is missing the Linux runtime')
  const runtime = dirname(manifest)
  const abi = (await readFile(join(toolDirectory, 'core-abi-version'), 'utf8')).trim()
  if (verifyLinuxRuntime(runtime, abi).arch !== arch)
    throw new Error('The One Linux runtime does not match this host architecture')

  process.env.NODE_ENV = 'production'
  process.env.ONE_PLATFORM = 'linux'
  const output = resolve(root, values.out, 'linux')
  await mkdir(dirname(output), { recursive: true })
  const work = await mkdtemp(join(dirname(output), '.linux-build-'))
  try {
    const { code, nativeApp } = await bundleDesktopApp({
      platform: 'linux',
      root,
      output: work,
      dependencyRoot: await realpath(toolDirectory),
    })
    await writeFile(join(work, 'app.js'), code)
    await writeFile(
      join(work, 'run'),
      `#!/bin/sh
exec "$(dirname "$(readlink -f "$0")")/one-linux-host" ${quote(nativeApp?.ios?.bundleId ?? 'dev.one.App')} ${quote(nativeApp?.displayName ?? nativeApp?.name ?? 'One')}
`,
      { mode: 0o755 },
    )
    for (const name of linuxRuntimeFiles)
      await copyFile(join(runtime, name), join(work, name))
    await mkdir(output, { recursive: true })
    for (const name of [...linuxRuntimeFiles, 'app.js', 'run'])
      await rename(join(work, name), join(output, name))
  } finally {
    await rm(work, { recursive: true, force: true })
  }
  return join(output, positionals.length ? 'run' : 'one-linux-host')
}
