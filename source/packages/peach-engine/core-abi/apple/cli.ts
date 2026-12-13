import { readFileSync } from 'node:fs'
import { dirname, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { findProjectModule } from '@one/bundler/module-resolver'
import { runUpdatesPublish } from '../../../one-v3/src/updates/updatesCli'
import { assembleInstalledAppleApp } from './assemble'
import { appleRuntimePackageName, readAppleRuntime } from './runtime'
import type { AppleSDK } from './link'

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
  const sdk: AppleSDK | undefined =
    target === 'ios-simulator'
      ? 'iphonesimulator'
      : target === 'ios'
        ? 'iphoneos'
        : target === 'macos'
          ? 'macosx'
          : undefined
  if (!sdk || positionals.length !== 1)
    throw new Error(
      'usage: one-native <ios-simulator|ios|macos> [--runtime <directory>] [--out <directory>] [--signing-identity <name>] [--provisioning-profile <file>] [--entitlements <plist>] [--version <x.y.z> --build-number <n> --update-feed <appcast url> [--package-only]]',
    )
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
  const manifest = values.runtime
    ? resolve(values.runtime, 'runtime.json')
    : (findProjectModule(root, appleRuntimePackageName(sdk) + '/runtime.json') ??
      findProjectModule(root, appleRuntimePackageName(sdk, true) + '/runtime.json'))
  if (!manifest) throw new Error(`This One release is missing the runtime for ${target}`)
  console.log(
    await assembleInstalledAppleApp({
      root,
      output: resolve(values.out, target),
      runtime: readAppleRuntime(dirname(manifest), sdk, abi),
      toolDirectory,
      sdk,
      mac,
    }),
  )
}
