import { execFileSync } from 'node:child_process'
import {
  copyFileSync,
  existsSync,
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
import { resolveReactNativeManifest } from '../../../one-native-engine/src/hostPackages'
import { writeNativeAssets } from '../../../one-native-engine/src/nativeAssets'
import { requireNitroGenerator } from '../../../one-native-engine/src/serviceGraph'
import { generateAndroidApp } from '../../../one-v3/src/build/iosApp'
import { embeddedUpdate } from '../../../one-v3/src/updates/embeddedUpdate'
import { readZipEntry, readZipFile } from '../build/zip'
import { compileBunProgram } from '../closure/bun-program'
import { androidArchiveClasses } from './archive-inputs'
import { packageExpoHost } from './expo-host'
import {
  androidAppNativeSources,
  androidConfiguredServices,
  androidLinkedArchives,
  androidLinkedServices,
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
import { type AndroidReleaseSigning, sdkTools } from './package-apk'
import {
  androidABI,
  androidHostKey,
  readAndroidRuntime,
  type AndroidRuntimeTarget,
} from './runtime'
import { androidNdkTool, jdkTool, requireJdk } from './sdk'
import { androidServiceLibraries } from './service-inputs'
import type { AndroidModuleInputs } from '@one/bundler/android-modules'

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
      jdkTool('keytool'),
      [
        '-J-Duser.language=en',
        '-list',
        '-v',
        '-keystore',
        keystore,
        '-storepass:env',
        storePassword,
      ],
      { encoding: 'utf8', windowsHide: true },
    )
    const keys = [
      ...listing.matchAll(
        /^Alias name: (.+)\r?\n(?:.+\r?\n)*?Entry type: PrivateKeyEntry$/gm,
      ),
    ]
    if (keys.length !== 1)
      throw new Error(
        `${keystore} holds ${keys.length} keys; set ONE_ANDROID_KEY_ALIAS to choose one`,
      )
    alias = keys[0][1]
  }
  return { keystore, alias, storePassword, keyPassword }
}

export async function assembleInstalledAndroidApp({
  root,
  output,
  runtimeDirectory,
  toolDirectory,
  target,
  abi,
  unsigned,
  keystore,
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
  keystore?: string
  version?: string
  versionCode?: number
  // a development app loads and reloads its bundle from this dev server URL
  devURL?: URL
}) {
  requireJdk()
  const signing = keystore ? releaseSigning(keystore) : undefined
  mkdirSync(output, { recursive: true })
  const runtime = readAndroidRuntime(
    runtimeDirectory,
    target,
    abi,
    output,
    join(toolDirectory, 'bin/one-linux-vm'),
  )
  const { sdk } = sdkTools(37, process.env.ANDROID_NDK_ROOT ? undefined : runtime.ndk)
  const ndk = process.env.ANDROID_NDK_ROOT || join(sdk, 'ndk', runtime.ndk)
  const strip = androidNdkTool(ndk, 'llvm-strip')
  if (!existsSync(strip))
    throw new Error(
      `Missing Android NDK tool ${strip}. Set ANDROID_NDK_ROOT to an installed NDK or install ndk;${runtime.ndk} and unset ANDROID_NDK_ROOT.`,
    )
  // gradle and the sdk tools the build starts find the same sdk
  process.env.ANDROID_HOME = sdk
  const app = await generateAndroidApp(root, output)
  const native = app.options.native
  if (!native)
    throw new Error('Remove native: false from one.config.ts to build for Android')
  // a release keeps its application id for good, so it names one; other builds derive it as iOS does
  if ((signing || unsigned) && !native.app?.android?.applicationId)
    throw new Error(
      'Set native.app.android.applicationId in one.config.ts to build an Android release',
    )
  const configured = androidApp(root, native.app)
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
  const services = androidConfiguredServices(manifest)
  if (reactNative && Object.values(services).some(Boolean))
    throw new Error(
      'The One React Native runtime has no push, on-device language model, Google Maps or Play Integrity services',
    )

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
  const appModules = graph.androidModules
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
      compiler: runtime.compiler,
      entry: fileURLToPath(new URL('./dev-entry.ts', import.meta.url)),
      aot: false,
      define: { ONE_ANDROID_DEV_BUNDLE_URL: JSON.stringify(devURL.href) },
      template: runtime.template,
      outfile: program,
      work: output,
    })
  else if (graph.aot)
    compileBunProgram({
      compiler: runtime.compiler,
      entry: graph.aot.entry,
      workerEntries: graph.aot.workerEntries,
      aot: true,
      trim: true,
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
  rmSync(join(inputs, 'lib'), { recursive: true, force: true })
  mkdirSync(libraries, { recursive: true })
  const nativeLibraries: [name: string, library: string][] = [
    ['libbun.so', program],
    ['libpeach.so', host],
  ]
  for (const [name, file] of [
    ['physics', 'libOnePhysics.so'],
    ['ktx2', 'libOneKtx2.so'],
  ] as const) {
    if (graph.oneLinkSet && !graph.oneLinkSet[name]) continue
    const library = runtime.gameLibraries.get(name)
    if (!library) throw new Error('The installed One runtime has no ' + name)
    nativeLibraries.push([file, library])
  }
  for (const [name, library] of nativeLibraries)
    execFileSync(strip, ['--strip-all', '-o', join(libraries, name), library], {
      stdio: 'inherit',
      windowsHide: true,
    })
  // a release build keeps the unstripped libraries so its native crash frames can be symbolicated
  const symbols = devURL === undefined ? join(inputs, 'symbols') : undefined
  rmSync(join(inputs, 'symbols'), { recursive: true, force: true })
  if (symbols) {
    mkdirSync(join(symbols, androidABI(target)), { recursive: true })
    for (const [name, library] of nativeLibraries)
      copyFileSync(library, join(symbols, androidABI(target), name))
  }
  // development and React Native apps carry no link set and keep every optional feature
  const linkSet = reactNative ? undefined : graph.oneLinkSet
  const linked = {
    billing: !reactNative && !linkSet?.omittedServices.has('OnePurchases'),
    review: !reactNative && !linkSet?.omittedServices.has('OneStoreReview'),
    camera: !linkSet || linkSet.groups.includes('media'),
    video: !linkSet || linkSet.groups.includes('video'),
    ...services,
  }
  // an app or package keeps its own copy of a library the runtime ships but this app leaves out
  const shipped = androidLinkedArchives(runtime.archives, linked)
  const nitro = graph.nitroPackages.length
    ? await nitroPackageInputs({
        root,
        output,
        runtime,
        target,
        packages: graph.nitroPackages,
        ndk,
        shipped,
      })
    : null
  if (reactNative || nitro)
    copyFileSync(runtime.nitro.library, join(libraries, 'libpeachnitro.so'))
  if (nitro) {
    // packages may bundle their own C++ runtime; the add-on links react-android's, and
    // React Native's Gradle plugin likewise keeps one
    writeFileSync(
      join(libraries, 'libc++_shared.so'),
      readZipEntry(
        readZipFile(nitro.reactAndroid),
        `jni/${androidABI(target)}/libc++_shared.so`,
      ),
    )
  }
  // an app with Kotlin modules or routes compiles just its own sources
  // against the runtime; an app with neither runs no Gradle at all
  const appKotlin = appModules
    ? await appKotlinInputs({
        root,
        output,
        runtime,
        ndk,
        modules: appModules,
        shipped,
      })
    : []
  // a service library may need one an unlinked feature leaves out
  const runtimeLibraries = await androidServiceLibraries(
    androidLinkedServices
      .filter((service) => linked[service.name])
      .map((service) => service.library),
    shipped,
    runtime.serviceLock,
  )
  const serviceClasses = androidLinkedServices.map((service) => {
    const classes = runtime.services.get(service.name)
    if (!classes) throw new Error('The installed One runtime has no ' + service.name)
    return linked[service.name] ? classes.linked : classes.unlinked
  })
  const appPath = join(output, unsigned ? 'app-release-unsigned.apk' : 'app.apk')
  const nativeSources = appKotlin.length
    ? androidAppNativeSources(linked)
    : androidNoNativeSources(linked)
  if (graph.reactNativeLibraries.some((path) => basename(path) === 'expo-modules-core')) {
    packageExpoHost({
      root,
      inputs,
      runtime,
      abi: androidABI(target),
      nativeSources,
      appPath,
      applicationId: manifest.android.applicationId,
      version: manifest.version,
      versionCode: manifest.android.versionCode,
      unsigned,
      signing,
    })
    return { appPath, manifest }
  }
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
    nativeSources,
    output: appPath,
    unsigned,
    signing,
    java: nitro ? [nitro.activity] : [],
    jars: [
      runtime.classes,
      ...serviceClasses,
      ...[...runtimeLibraries, ...(nitro?.archives ?? []), ...appKotlin].filter(
        (file) => extname(file) === '.jar',
      ),
    ],
    archives: [...runtimeLibraries, ...(nitro?.archives ?? []), ...appKotlin].filter(
      (file) => extname(file) === '.aar',
    ),
    excludeNativeLibraries: nitro ? ['libc++_shared.so'] : [],
    development: devURL !== undefined,
    nativeSymbols: symbols,
  })
  return { appPath, manifest }
}

// an app that has not named its Android identity builds, as on iOS, under the
// bundle id iOS derives from the app name
export function androidApp(root: string, app: OneNativeApp | undefined) {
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
  shipped,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAndroidRuntime>
  target: AndroidRuntimeTarget
  packages: readonly string[]
  ndk: string
  shipped: string[]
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
  const installed = new Set(shipped.flatMap((file) => androidArchiveClasses(file)))
  const reactAndroid = built.files.find(
    (file) => basename(file) === `react-android-${runtime.nitro.reactNative}-release.aar`,
  )
  if (!reactAndroid) throw new Error('The Nitro package build resolved no react-android')
  return {
    reactAndroid,
    archives: built.files.filter(
      (file) => !androidArchiveClasses(file).some((name) => installed.has(name)),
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
  shipped,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAndroidRuntime>
  ndk: string
  modules: AndroidModuleInputs
  shipped: string[]
}) {
  const inputs = join(output, 'app-kotlin')
  const { archive } = await buildAndroidKotlinSources({
    app: root,
    sources: modules.sources,
    imported: modules.imported,
    inputs,
    ndk,
    appModules: modules,
    installed: { compileOnly: runtime.archives },
  })
  const directory = join(inputs, androidModuleArchiveDirectory)
  const files = readdirSync(directory)
    .sort()
    .map((file) => join(directory, file))
  const installed = new Set(shipped.flatMap((file) => androidArchiveClasses(file)))
  return files.filter(
    (file) =>
      basename(file) === basename(archive) ||
      !androidArchiveClasses(file).some((name) => installed.has(name)),
  )
}
