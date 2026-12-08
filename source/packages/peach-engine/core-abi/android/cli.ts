import { readFileSync } from 'node:fs'
import { dirname, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { findProjectModule } from '@one/bundler/module-resolver'
import { assembleInstalledAndroidApp } from './assemble'
import { androidRuntimePackageName } from './runtime'

export async function buildInstalledAndroidApp(
  toolDirectory: string,
  args = process.argv.slice(2),
) {
  const { positionals, values } = parseArgs({
    args,
    allowPositionals: true,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
      project: { type: 'string', default: process.cwd() },
      unsigned: { type: 'boolean', default: false },
    },
  })
  const [target] = positionals
  if ((target !== 'android' && target !== 'android-x86_64') || positionals.length !== 1)
    throw new Error(
      'usage: one-native <android|android-x86_64> [--runtime <directory>] [--out <directory>] [--unsigned]',
    )
  if (process.platform !== 'linux' || process.arch !== 'x64')
    throw new Error('One Android builds require a Linux x86_64 host')
  const root = resolve(values.project)
  const runtimePackage = androidRuntimePackageName(target)
  const manifest = values.runtime
    ? resolve(values.runtime, 'runtime.json')
    : findProjectModule(root, runtimePackage + '/runtime.json')
  if (!manifest) throw new Error(`This One release is missing the runtime for ${target}`)
  // the app graph reads the selected platform and mode from the environment
  process.env.NODE_ENV = 'production'
  process.env.ONE_PLATFORM = 'android'
  const abi = readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim()
  return assembleInstalledAndroidApp({
    root,
    output: resolve(values.out, target),
    runtimeDirectory: dirname(manifest),
    toolDirectory,
    target,
    abi,
    unsigned: values.unsigned,
  })
}
