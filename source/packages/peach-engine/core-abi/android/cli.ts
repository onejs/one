import { execFileSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { dirname, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { findProjectModule } from '@one/bundler/module-resolver'
import { assembleInstalledAndroidApp } from './assemble'
import { androidRuntimePackageName } from './runtime'
import type { AndroidReleaseSigning } from './package-apk'

// the keystore's passwords and, when it holds more than one key, the alias
function releaseSigning(keystore: string): AndroidReleaseSigning {
  const storePassword = 'ONE_ANDROID_KEYSTORE_PASSWORD'
  if (!process.env[storePassword])
    throw new Error(`Set ${storePassword} to sign with ${keystore}`)
  const keyPassword = process.env.ONE_ANDROID_KEY_PASSWORD
    ? 'ONE_ANDROID_KEY_PASSWORD'
    : storePassword
  let alias = process.env.ONE_ANDROID_KEY_ALIAS
  if (!alias) {
    const listing = execFileSync(
      'keytool',
      [
        '-J-Duser.language=en',
        '-list',
        '-v',
        '-keystore',
        keystore,
        '-storepass:env',
        storePassword,
      ],
      { encoding: 'utf8' },
    )
    const keys = [
      ...listing.matchAll(/^Alias name: (.+)\n(?:.+\n)*?Entry type: PrivateKeyEntry$/gm),
    ]
    if (keys.length !== 1)
      throw new Error(
        `${keystore} holds ${keys.length} keys; set ONE_ANDROID_KEY_ALIAS to choose one`,
      )
    alias = keys[0][1]
  }
  return { keystore, alias, storePassword, keyPassword }
}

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
  // the Android Bun writes the app's AoT image: on Linux x86_64 (natively for x86_64, under
  // user-mode qemu for arm64), and in a Linux VM on Apple silicon, with Rosetta for x86_64
  if (
    !(process.platform === 'linux' && process.arch === 'x64') &&
    !(process.platform === 'darwin' && process.arch === 'arm64')
  )
    throw new Error(
      'One Android builds run on Linux x86_64 (on Windows, inside WSL 2) or an Apple silicon Mac',
    )
  const root = resolve(values.project)
  const manifest = values.runtime
    ? resolve(values.runtime, 'runtime.json')
    : (findProjectModule(root, androidRuntimePackageName(target) + '/runtime.json') ??
      findProjectModule(root, androidRuntimePackageName(target, true) + '/runtime.json'))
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
    signing: keystore ? releaseSigning(resolve(keystore)) : undefined,
    version,
    versionCode: buildNumber === undefined ? undefined : Number(buildNumber),
  })
}
