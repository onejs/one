#!/usr/bin/env bun
// builds an app's Android APK from this checkout's engine source, as ../ios/iosRelease.ts
// does for iOS, so an app pinned to a One commit needs no installed release.
// usage: bun androidRelease.ts --root <app> [--out <dir>] [--target android|android-x86_64] [--unsigned]
import { execFileSync } from 'node:child_process'
import { chmodSync, cpSync, mkdirSync, rmSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { bunExecutable } from '@one/bundler/bun-process'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { androidGameLibrary } from 'peach-engine/core-abi/android/gameLibraries'
import { linkAndroidHost } from 'peach-engine/core-abi/android/link-host'
import {
  linuxVMLauncher,
  restoreLinuxVMKernel,
} from 'peach-engine/core-abi/android/linux-vm/kernel'
import {
  androidBunCompiler,
  androidBunCompilerFiles,
  restoreAndroidBunEngine,
} from 'peach-engine/core-abi/android/prepare-bun-engine'
import { androidABI } from 'peach-engine/core-abi/android/runtime'
import { androidBunNdk } from 'peach-engine/core-abi/android/sdk'
import { hostBunCompiler } from 'peach-engine/core-abi/closure/bun-compiler'
import { compileBunProgram } from 'peach-engine/core-abi/closure/bun-program'
import { ktx2, physics } from 'peach-engine/core-abi/world/libraries'
import { withKernelLock } from '../../../../../scripts/lib/kernel-lock'
import { writeAndroidModulesPlan } from '../../../../one-native-engine/src/androidModuleInputs'
import { writeNativeAssets } from '../../../../one-native-engine/src/nativeAssets'
import { generateAndroidApp } from '../iosApp'
import type { AndroidRuntimeTarget } from 'peach-engine/core-abi/android/runtime'

const repo = resolve(import.meta.dirname, '../../../../..')

// a Mac runs the Android Bun in the Linux VM the installed CLI boots, whose kernel
// executes the sysroot's linker, so the staged copy keeps it executable
async function androidCompiler(
  engine: string,
  target: AndroidRuntimeTarget,
  work: string,
): Promise<[string, ...string[]]> {
  if (process.platform !== 'darwin') return androidBunCompiler(engine, target)
  const { bun, sysroot } = androidBunCompilerFiles(engine, target)
  const staged = join(work, 'android-sysroot')
  rmSync(staged, { recursive: true, force: true })
  cpSync(sysroot, staged, { recursive: true })
  chmodSync(join(staged, 'system/bin/linker64'), 0o755)
  return [linuxVMLauncher(), await restoreLinuxVMKernel(), staged, bun]
}
const abi = join(repo, 'packages/peach-engine/core-abi')

export async function buildAndroidNativeApp({
  project,
  target,
  out,
  serverUrl,
  engine,
  unsigned,
}: {
  project: string
  target: AndroidRuntimeTarget
  out: string
  serverUrl?: string
  engine?: string
  unsigned: boolean
}) {
  const sdk = process.env.ANDROID_HOME ?? process.env.ANDROID_SDK_ROOT
  if (!sdk) throw new Error('Set ANDROID_HOME to the builder Android SDK')
  const template = engine ? resolve(engine) : await restoreAndroidBunEngine(target)
  const core = join(out, 'core')
  const inputs = join(out, 'native')
  const ndk = process.env.ANDROID_NDK_ROOT ?? join(sdk, 'ndk', androidBunNdk)
  const env: NodeJS.ProcessEnv = {
    ...process.env,
    ANDROID_HOME: sdk,
    ANDROID_NDK_ROOT: ndk,
    NODE_ENV: 'production',
    ONE_PLATFORM: 'android',
    PEACH_CLOSURE_OUT: core,
  }
  if (serverUrl) env.ONE_SERVER_URL = serverUrl
  else delete env.ONE_SERVER_URL
  const run = (...args: string[]) =>
    execFileSync(bunExecutable, ['--no-env-file', ...args], {
      cwd: repo,
      env,
      stdio: 'inherit',
    })

  return withKernelLock(out + '.lock', async () => {
    mkdirSync(out, { recursive: true })
    console.log('[phase] building_native')
    run(join(abi, 'closure/prepare-native.ts'), target)
    run(join(abi, 'closure/build.ts'), target, 'library')

    // graph plugins run in this process and read the selected environment
    Object.assign(process.env, env)
    if (!serverUrl) delete process.env.ONE_SERVER_URL
    const app = await generateAndroidApp(project, out)
    const native = app.options.native
    const manifest = native && native.app
    if (!manifest || !manifest.android)
      throw new Error('configure native.app.android in one.config.ts')
    const { aot, drawing, nativeAssets, oneLinkSet, androidModules } =
      await bundleCoreApp({
        root: project,
        entry: app.entry,
        routerRoot: app.routerRoot,
        oneOptions: app.options,
        platform: 'android',
        compiled: true,
        output: out,
        bun: bunExecutable,
      })
    writeNativeAssets(join(inputs, 'assets'), nativeAssets)
    writeAndroidModulesPlan(inputs, androidModules)
    if (!aot) throw new Error('Android app bundle did not produce a compile entry')
    const program = join(out, 'libbun.so')
    console.log('[phase] compiling_app')
    compileBunProgram({
      compiler: hostBunCompiler(await androidCompiler(template, target, out)),
      entry: aot.entry,
      workerEntries: aot.workerEntries,
      aot: true,
      tsconfig: join(out, 'aot/tsconfig.json'),
      define: aot.graph.define,
      template: join(template, 'libbun.so'),
      outfile: program,
      work: out,
    })

    console.log('[phase] linking_native')
    const libraries = join(inputs, 'lib', androidABI(target))
    for (const library of [physics, ktx2]) {
      rmSync(join(libraries, `lib${library.framework}.so`), { force: true })
      if (!oneLinkSet || oneLinkSet[library.name])
        await androidGameLibrary(library, {
          target,
          ndk,
          engine: template,
          output: libraries,
        })
    }
    const reactNative = native && native.reactNative
    if (
      reactNative &&
      androidModules &&
      (androidModules.maven.length || androidModules.archives.length)
    )
      throw new Error(
        'Android modules with one.android.json dependencies require native.reactNative: false',
      )
    const appModules = !reactNative && Boolean(androidModules)
    await linkAndroidHost({
      target,
      corePath: join(core, target),
      bunLibrary: program,
      jscHeaders: join(template, 'jsc'),
      embedHeaders: template,
      inputs,
      nitroApp: reactNative || appModules ? project : undefined,
      oneServices: reactNative,
      sqlite: reactNative,
      appModules,
      androidModules: appModules ? androidModules : undefined,
      drawing,
      omittedServices: oneLinkSet?.omittedServices,
    })
    console.log('[phase] packaging')
    const appPath = join(out, unsigned ? 'app-release-unsigned.apk' : 'app.apk')
    run(
      join(abi, 'android/build.ts'),
      project,
      inputs,
      reactNative ? 'dev.peach.core.PeachOneActivity' : 'dev.peach.core.PeachActivity',
      appPath,
      ...Array.from(oneLinkSet?.omittedServices ?? [], (name) => '--omit=' + name),
      // the camera and the video player follow their link groups
      ...['media', 'video']
        .filter((group) => oneLinkSet && !oneLinkSet.groups.includes(group))
        .map((group) => '--omit=' + group),
      ...(unsigned ? ['--unsigned'] : []),
    )
    return { appPath, manifest }
  })
}

if (import.meta.main) {
  const { values } = parseArgs({
    options: {
      root: { type: 'string', default: '.' },
      out: { type: 'string', default: 'dist/android' },
      target: { type: 'string', default: 'android' },
      unsigned: { type: 'boolean', default: false },
    },
  })
  const { target } = values
  if (target !== 'android' && target !== 'android-x86_64')
    throw new Error('--target must be android or android-x86_64')
  const { appPath } = await buildAndroidNativeApp({
    project: resolve(values.root),
    target,
    out: resolve(values.out),
    serverUrl: process.env.ONE_SERVER_URL,
    unsigned: values.unsigned,
  })
  console.log(appPath)
}
