import { execFileSync } from 'node:child_process'
import {
  copyFileSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, extname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { resolveAppleApp, type OneNativeApp } from '@one/bundler/project-options'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { androidModuleInputs } from '../../../one-native-engine/src/androidModuleInputs'
import { resolveReactNativeManifest } from '../../../one-native-engine/src/hostPackages'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import { requireNitroGenerator } from '../../../one-native-engine/src/serviceGraph'
import { androidPushConfig } from '../../../one-v3/src/build/android/androidAppShell'
import { androidKotlinSourceFiles } from '../../../one-v3/src/build/android/androidKotlinRoutes'
import { generateAndroidApp } from '../../../one-v3/src/build/iosApp'
import { embeddedUpdate } from '../../../one-v3/src/updates/embeddedUpdate'
import { compileBunProgram } from '../closure/bun-program'
import {
  androidAppNativeSources,
  androidNoNativeSources,
  packageAndroidHost,
} from './host-apk'
import {
  androidModuleArchiveDirectory,
  buildAndroidKotlinSources,
} from './native-sources'
import {
  buildAndroidNitroPackages,
  nitroActivity,
  nitroActivitySource,
} from './nitro-packages'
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
  devURL,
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
  // a development app loads and reloads its bundle from this dev server URL
  devURL?: URL
}) {
  const sdk = process.env.ANDROID_HOME ?? process.env.ANDROID_SDK_ROOT
  if (!sdk) throw new Error('Set ANDROID_HOME to the Android SDK')
  process.env.ANDROID_HOME = sdk
  mkdirSync(output, { recursive: true })
  const runtime = readAndroidRuntime(
    runtimeDirectory,
    target,
    abi,
    output,
    join(toolDirectory, 'bin/one-linux-vm'),
  )
  const app = await generateAndroidApp(root, output)
  const native = app.options.native
  const configured = native && (devURL ? androidDevApp(root, native.app) : native.app)
  if (!native || !configured || !configured.android)
    throw new Error('configure native.app.android in one.config.ts')
  // without app.icon the app shows One's icon, which a Play release must not ship
  if (signing && !configured.icon)
    throw new Error('a signed Android release requires app.icon')
  const manifest = {
    ...configured,
    version: version ?? configured.version,
    android: {
      ...configured.android,
      versionCode: versionCode ?? configured.android.versionCode,
    },
  }
  const reactNative = native.reactNative
  if (reactNative) {
    if (!runtime.features.includes('reactNative'))
      throw new Error(
        'Set native.reactNative to false to use the prebuilt One Android runtime',
      )
    // the runtime's react-android archives came from one react-native version
    const appManifest = resolveReactNativeManifest(
      createRequire(join(root, 'package.json')),
    )
    if (!appManifest)
      throw new Error(
        `Add react-native@${runtime.nitro.reactNative} to build a React Native app`,
      )
    const version = JSON.parse(readFileSync(appManifest, 'utf8')).version
    if (version !== runtime.nitro.reactNative)
      throw new Error(
        `This One release builds React Native ${runtime.nitro.reactNative} apps; the app has react-native@${version}. Add react-native@${runtime.nitro.reactNative}.`,
      )
  } else if (runtime.features.includes('reactNative'))
    throw new Error(
      'Set native.reactNative to true to use the One React Native Android runtime',
    )
  const kotlinRoutes = await androidKotlinSourceFiles(root, app.options)
  const appModules = androidModuleInputs(root, app.options)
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
    compiled: !devURL,
  })
  if (graph.nativeAssets?.size && !runtime.features.includes('bundledAssets'))
    throw new Error('Install a One Android runtime with bundled asset support')
  const features = graph.drawing ? ['drawing'] : []
  const missing = features.filter((feature) => !runtime.features.includes(feature))
  if (missing.length)
    throw new Error('The installed One runtime is missing: ' + missing.join(', '))
  const host = runtime.hosts.get(androidHostKey(features))
  if (!host) throw new Error('The installed One runtime has no host for ' + features)

  console.log('[phase] compiling_app')
  const program = join(output, 'libbun.so')
  if (devURL)
    compileBunProgram({
      command: runtime.compiler,
      entry: fileURLToPath(new URL('./dev-entry.ts', import.meta.url)),
      aot: false,
      define: { ONE_ANDROID_DEV_BUNDLE_URL: JSON.stringify(devURL.href) },
      template: runtime.template,
      outfile: program,
      work: output,
    })
  else if (graph.aot)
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
  else throw new Error('The Android build produced no AoT graph')

  console.log('[phase] packaging')
  const inputs = join(output, 'native')
  writeNativeAssets(join(inputs, 'assets'), graph.nativeAssets)
  const updatesConfig = join(inputs, 'assets/one-updates.json')
  const updates =
    !devURL &&
    embeddedUpdate({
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
  const nitro = graph.nitroPackages.length
    ? await nitroPackageInputs({
        root,
        output,
        runtime,
        target,
        packages: graph.nitroPackages,
        ndk,
      })
    : null
  if (nitro) {
    copyFileSync(runtime.nitro.library, join(libraries, 'libpeachnitro.so'))
    // packages may bundle their own C++ runtime; the add-on links react-android's, and
    // React Native's Gradle plugin likewise keeps one
    writeFileSync(
      join(libraries, 'libc++_shared.so'),
      execFileSync(
        'unzip',
        ['-p', nitro.reactAndroid, `jni/${androidABI(target)}/libc++_shared.so`],
        { maxBuffer: 64 * 1024 * 1024 },
      ),
    )
  }
  // an app with Kotlin modules or routes compiles just its own sources
  // against the runtime; an app with neither runs no Gradle at all
  const appKotlin =
    appModules || kotlinRoutes.length
      ? await appKotlinInputs({
          root,
          output,
          runtime,
          ndk,
          modules: appModules ?? { sources: [], archives: [], maven: [] },
          routes: kotlinRoutes,
        })
      : []
  const appPath = join(output, unsigned ? 'app-release-unsigned.apk' : 'app.apk')
  await packageAndroidHost({
    manifest,
    root,
    inputs,
    activity: nitro
      ? nitroActivity
      : reactNative
        ? 'dev.peach.core.PeachReactActivity'
        : 'dev.peach.core.PeachActivity',
    reactActivity: reactNative,
    nativeSources: appKotlin.length ? androidAppNativeSources : androidNoNativeSources,
    output: appPath,
    unsigned,
    signing,
    java: nitro ? [nitro.activity] : [],
    jars: [
      runtime.classes,
      ...[...runtime.archives, ...(nitro?.archives ?? []), ...appKotlin].filter(
        (file) => extname(file) === '.jar',
      ),
    ],
    archives: [...runtime.archives, ...(nitro?.archives ?? []), ...appKotlin].filter(
      (file) => extname(file) === '.aar',
    ),
    excludeNativeLibraries: nitro ? ['libc++_shared.so'] : [],
  })
  return { appPath, manifest }
}

// a development app runs before the project names its Android identity, as iOS development
// does, under the bundle id iOS would derive from the app name
export function androidDevApp(root: string, app: OneNativeApp | undefined) {
  const resolved = resolveAppleApp(root, app)
  return {
    ...resolved,
    android: {
      ...resolved.android,
      applicationId:
        resolved.android?.applicationId ?? resolved.ios.bundleId.replaceAll('-', '_'),
    },
  }
}

// compiles the Nitro packages the app imports with Gradle, against the
// react-native-nitro-modules version the runtime's Nitro add-on links
async function nitroPackageInputs({
  root,
  output,
  runtime,
  target,
  packages,
  ndk,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAndroidRuntime>
  target: AndroidRuntimeTarget
  packages: readonly string[]
  ndk: string
}) {
  const nitroRoot = dirname(
    createRequire(join(root, 'package.json')).resolve(
      'react-native-nitro-modules/package.json',
    ),
  )
  const version = JSON.parse(
    readFileSync(join(nitroRoot, 'package.json'), 'utf8'),
  ).version
  if (version !== runtime.nitro.version)
    throw new Error(
      `This One release links react-native-nitro-modules ${runtime.nitro.version}; the app has ${version}. Add react-native-nitro-modules@${runtime.nitro.version}.`,
    )
  for (const nitroPackage of packages)
    requireNitroGenerator(nitroPackage, runtime.nitro.version)
  const built = await buildAndroidNitroPackages({
    app: root,
    roots: packages,
    nitro: nitroRoot,
    reactNative: runtime.nitro.reactNative,
    abi: androidABI(target),
    ndk,
    work: output,
  })
  // the runtime's own archives win over Gradle's copy of the same artifact
  // the runtime's archives already resolved newer copies of the AndroidX and Facebook
  // libraries a package's Gradle graph also pulls in, sometimes under renamed artifacts
  const installed = new Set(
    runtime.archives.flatMap((file) => archiveClasses(file, output)),
  )
  const reactAndroid = built.files.find((file) =>
    file.endsWith(`/react-android-${runtime.nitro.reactNative}-release.aar`),
  )
  if (!reactAndroid) throw new Error('The Nitro package build resolved no react-android')
  return {
    reactAndroid,
    archives: built.files.filter(
      (file) => !archiveClasses(file, output).some((name) => installed.has(name)),
    ),
    activity: nitroActivitySource(join(output, 'nitro-java'), built.libraries),
  }
}

// compiles the app's Kotlin modules and routes against the runtime's
// archives and drops the artifacts the runtime already ships, as the Nitro
// package inputs do
async function appKotlinInputs({
  root,
  output,
  runtime,
  ndk,
  modules,
  routes,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAndroidRuntime>
  ndk: string
  modules: NonNullable<ReturnType<typeof androidModuleInputs>>
  routes: string[]
}) {
  const inputs = join(output, 'app-kotlin')
  const { archive } = await buildAndroidKotlinSources({
    app: root,
    sources: [...new Set([...modules.sources, ...routes])].sort(),
    inputs,
    ndk,
    appModules: modules,
    installed: {
      compileOnly: runtime.archives,
      work: join(output, 'app-kotlin-work'),
    },
  })
  const directory = join(inputs, androidModuleArchiveDirectory)
  const files = readdirSync(directory)
    .sort()
    .map((file) => join(directory, file))
  const installed = new Set(
    runtime.archives.flatMap((file) => archiveClasses(file, output)),
  )
  return files.filter(
    (file) =>
      basename(file) === basename(archive) ||
      !archiveClasses(file, output).some((name) => installed.has(name)),
  )
}

function archiveClasses(file: string, work: string) {
  const list = (jar: string) =>
    execFileSync('unzip', ['-Z1', jar], { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 })
      .split('\n')
      .filter((name) => name.endsWith('.class'))
  if (extname(file) === '.jar') return list(file)
  const entries = execFileSync('unzip', ['-Z1', file], { encoding: 'utf8' }).split('\n')
  if (!entries.includes('classes.jar')) return []
  const bytes = execFileSync('unzip', ['-p', file, 'classes.jar'], {
    maxBuffer: 256 * 1024 * 1024,
  })
  // a zip with no entries is its 22-byte end record alone, which unzip rejects
  if (bytes.length <= 22) return []
  const jar = join(work, 'archive-classes.jar')
  writeFileSync(jar, bytes)
  return list(jar)
}
