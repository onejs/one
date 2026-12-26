import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { requireAndroidCompilerHost } from '@one/native-engine/native-hosts'
import { installedRuntimeDirectory } from '@one/native-engine/native-release'
import { assembleInstalledAndroidApp } from './assemble'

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
      version: { type: 'string' },
      'build-number': { type: 'string' },
      'signing-key': { type: 'string' },
    },
  })
  const [target] = positionals
  if ((target !== 'android' && target !== 'android-x86_64') || positionals.length !== 1)
    throw new Error(
      'usage: one-native <android|android-x86_64> [--runtime <directory>] [--out <directory>] [--unsigned | --signing-key <keystore>] [--version <x.y.z>] [--build-number <n>]',
    )
  const { version, 'build-number': buildNumber, 'signing-key': keystore } = values
  if (version !== undefined && !/^\d+\.\d+\.\d+$/.test(version))
    throw new Error('--version must be MAJOR.MINOR.PATCH')
  // Google Play's largest version code
  if (
    buildNumber !== undefined &&
    !(/^[1-9]\d*$/.test(buildNumber) && Number(buildNumber) <= 2100000000)
  )
    throw new Error('--build-number must be an integer from 1 to 2100000000')
  if (keystore && values.unsigned)
    throw new Error('--signing-key and --unsigned cannot be combined')
  requireAndroidCompilerHost()
  const root = resolve(values.project)
  const abi = readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim()
  return assembleInstalledAndroidApp({
    root,
    output: resolve(values.out, target),
    runtimeDirectory: await installedRuntimeDirectory(root, target, values.runtime),
    toolDirectory,
    target,
    abi,
    unsigned: values.unsigned,
    keystore: keystore ? resolve(keystore) : undefined,
    version,
    versionCode: buildNumber === undefined ? undefined : Number(buildNumber),
  })
}
