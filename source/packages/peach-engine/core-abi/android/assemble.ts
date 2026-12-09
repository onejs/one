import { execFileSync } from 'node:child_process'
import { copyFileSync, mkdirSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, extname, join } from 'node:path'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import { androidPushConfig } from '../../../one-v3/src/build/android/androidAppShell'
import { androidKotlinSourceFiles } from '../../../one-v3/src/build/android/androidKotlinRoutes'
import { generateAndroidApp } from '../../../one-v3/src/build/iosApp'
import { embeddedUpdate } from '../../../one-v3/src/updates/embeddedUpdate'
import { compileBunProgram } from '../closure/bun-program'
import { androidNoNativeSources, packageAndroidHost } from './host-apk'
import {
  androidABI,
  androidHostKey,
  readAndroidRuntime,
  type AndroidRuntimeTarget,
} from './runtime'
import type { AndroidReleaseSigning } from './package-apk'

export async function assembleInstalledAndroidApp({
  root,
  output,
  runtimeDirectory,
  toolDirectory,
  target,
  abi,
  unsigned,
  signing,
  version,
  versionCode,
}: {
  root: string
  output: string
  runtimeDirectory: string
  toolDirectory: string
  target: AndroidRuntimeTarget
  abi: string
  unsigned: boolean
  signing?: AndroidReleaseSigning
  version?: string
  versionCode?: number
}) {
  const sdk = process.env.ANDROID_HOME ?? process.env.ANDROID_SDK_ROOT
  if (!sdk) throw new Error('Set ANDROID_HOME to the Android SDK')
  process.env.ANDROID_HOME = sdk
  mkdirSync(output, { recursive: true })
  const runtime = readAndroidRuntime(runtimeDirectory, target, abi, output)
  const app = await generateAndroidApp(root, output)
  const native = app.options.native
  const configured = native ? native.app : undefined
  if (!native || !configured || !configured.android)
    throw new Error('configure native.app.android in one.config.ts')
  const manifest = {
    ...configured,
    version: version ?? configured.version,
    android: {
      ...configured.android,
      versionCode: versionCode ?? configured.android.versionCode,
    },
  }
  if (native.reactNative)
    throw new Error(
      'Set native.reactNative to false to use the prebuilt One Android runtime',
    )
  if (native.androidModules || (await androidKotlinSourceFiles(root, app.options)).length)
    throw new Error('This One runtime has no app-specific Kotlin build inputs')
  if (androidPushConfig(manifest) || manifest.android.languageModel)
    throw new Error('This One runtime has no push or on-device language model services')

  const graph = await bundleCoreApp({
    root,
    entry: app.entry,
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    dependencyRoot: realpathSync(toolDirectory),
    output,
    bun: process.execPath,
    platform: 'android',
    compiled: true,
  })
  if (graph.nativeAssets?.size && !runtime.features.includes('bundledAssets'))
    throw new Error('Install a One Android runtime with bundled asset support')
  if (!graph.aot) throw new Error('The Android build produced no AoT graph')
  const features = graph.drawing ? ['drawing'] : []
  const missing = features.filter((feature) => !runtime.features.includes(feature))
  if (missing.length)
    throw new Error('The installed One runtime is missing: ' + missing.join(', '))
  const host = runtime.hosts.get(androidHostKey(features))
  if (!host) throw new Error('The installed One runtime has no host for ' + features)

  console.log('[phase] compiling_app')
  const program = join(output, 'libbun.so')
  compileBunProgram({
    command: runtime.compiler,
    entry: graph.aot.entry,
    workerEntries: graph.aot.workerEntries,
    aot: true,
    tsconfig: join(output, 'aot/tsconfig.json'),
    define: graph.aot.graph.define,
    template: runtime.template,
    outfile: program,
    work: output,
  })

  console.log('[phase] packaging')
  const inputs = join(output, 'native')
  writeNativeAssets(join(inputs, 'assets'), graph.nativeAssets)
  const updatesConfig = join(inputs, 'assets/one-updates.json')
  const updates = embeddedUpdate({
    app: manifest,
    platform: 'Android',
    identity: [
      manifest.android.applicationId,
      manifest.version,
      manifest.android.versionCode,
    ],
    program,
    receipt: join(output, 'embedded-update.json'),
    loopback: target === 'android-x86_64' ? ['localhost', '127.0.0.1'] : [],
  })
  if (updates) {
    mkdirSync(dirname(updatesConfig), { recursive: true })
    writeFileSync(
      updatesConfig,
      JSON.stringify({ ...updates, applicationId: manifest.android.applicationId }),
    )
  } else rmSync(updatesConfig, { force: true })
  const libraries = join(inputs, 'lib', androidABI(target))
  mkdirSync(libraries, { recursive: true })
  const ndk = process.env.ANDROID_NDK_ROOT ?? join(sdk, 'ndk', runtime.ndk)
  execFileSync(
    join(ndk, 'toolchains/llvm/prebuilt', process.platform + '-x86_64', 'bin/llvm-strip'),
    ['--strip-all', '-o', join(libraries, 'libbun.so'), program],
    { stdio: 'inherit' },
  )
  copyFileSync(host, join(libraries, 'libpeach.so'))
  const appPath = join(output, unsigned ? 'app-release-unsigned.apk' : 'app.apk')
  await packageAndroidHost({
    manifest,
    root,
    inputs,
    activity: 'dev.peach.core.PeachActivity',
    reactActivity: false,
    nativeSources: androidNoNativeSources,
    output: appPath,
    unsigned,
    signing,
    java: [],
    jars: [
      runtime.classes,
      ...runtime.archives.filter((file) => extname(file) === '.jar'),
    ],
    archives: runtime.archives.filter((file) => extname(file) === '.aar'),
  })
  return { appPath, manifest }
}
