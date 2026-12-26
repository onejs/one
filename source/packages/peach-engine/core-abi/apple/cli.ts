import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { installedRuntimeDirectory } from '@one/native-engine/native-release'
import { runUpdatesPublish } from '../../../one-v3/src/updates/updatesCli'
import { assembleInstalledAppleApp } from './assemble'
import { appleSDK } from './link'
import { readAppleRuntime } from './runtime'

export async function publishInstalledAppleUpdate(args = process.argv.slice(2)) {
  return runUpdatesPublish(args, resolve(import.meta.dirname, '../../../..'))
}

export async function buildInstalledAppleApp(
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
      'signing-identity': { type: 'string' },
      'provisioning-profile': { type: 'string' },
      entitlements: { type: 'string' },
      version: { type: 'string' },
      'build-number': { type: 'string' },
      'update-feed': { type: 'string' },
      'package-only': { type: 'boolean' },
    },
  })
  const [target] = positionals
  if (
    (target !== 'ios' && target !== 'ios-simulator' && target !== 'macos') ||
    positionals.length !== 1
  )
    throw new Error(
      'usage: one-native <ios-simulator|ios|macos> [--runtime <directory>] [--out <directory>] [--signing-identity <name>] [--provisioning-profile <file>] [--entitlements <plist>] [--version <x.y.z> --build-number <n> --update-feed <appcast url> [--package-only]]',
    )
  const sdk = appleSDK(target)
  const mac = {
    signingIdentity: values['signing-identity'],
    provisioningProfile: values['provisioning-profile'],
    entitlements: values.entitlements,
    version: values.version,
    buildNumber: values['build-number'],
    updateFeed: values['update-feed'],
    packageOnly: values['package-only'],
  }
  if (sdk !== 'macosx' && Object.values(mac).some((value) => value !== undefined))
    throw new Error('Signing and distribution options apply to macOS builds')
  if (process.platform !== 'darwin' || process.arch !== 'arm64')
    throw new Error('One Apple builds require an Apple Silicon Mac with Xcode')
  const abi = readFileSync(resolve(toolDirectory, 'core-abi-version'), 'utf8').trim()
  const root = resolve(values.project)
  const directory = await installedRuntimeDirectory(root, target, values.runtime)
  console.log(
    await assembleInstalledAppleApp({
      root,
      output: resolve(values.out, target),
      runtime: readAppleRuntime(directory, sdk, abi),
      toolDirectory,
      sdk,
      mac,
    }),
  )
}
