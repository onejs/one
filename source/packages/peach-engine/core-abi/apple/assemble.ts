import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  lstatSync,
  mkdirSync,
  readFileSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { availableParallelism } from 'node:os'
import { basename, dirname, isAbsolute, join } from 'node:path'
import { resolveAppleApp } from '@one/bundler/project-options'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { resolveReactNativeManifest } from '../../../one-native-engine/src/hostPackages'
import { iosAppLinkSet, oneLinkSet } from '../../../one-native-engine/src/serviceGraph'
import {
  buildIOSArtwork,
  hasIOSAppLink,
  iosAppGroups,
  iosPushEnvironment,
  iosAppSwiftPackages,
  prepareIOSAppIntentPackages,
  prepareIOSHeadlessServices,
  simulatorEntitlementLinkFlags,
  validateIOSAppManifest,
} from '../../../one-v3/src/build/ios/iosAppShell'
import { generateIOSApp } from '../../../one-v3/src/build/iosApp'
import { appPackageInputs } from '../build/app-inputs'
import { finishIOSApp, prepareIOSAppProgram, prepareIOSDevProgram } from '../ios/assemble'
import { appleNitroModules } from '../native/nitro-build'
import { compileInstalledAppNative } from './app-native'
import { assembleInstalledMacApp, type InstalledMacOptions } from './assemble-mac'
import {
  checkDeferredFrameworkBindings,
  linkDeferredAppleFramework,
} from './deferred-framework'
import { appleTarget, linkAppleProgram, type AppleSDK } from './link'
import { linkInstalledSdkSelection } from './sdk-selection-link'
import { buildAppleSwiftPMDependencies } from './swiftpm-deps'
import type { readAppleRuntime } from './runtime'

// only retire the last bundle we produced, even in a shared --outdir
function recordBundle(root: string, bundle: string) {
  const output = dirname(bundle)
  const receipt = join(output, 'last-app')
  const identity = (path: string) => {
    const file = lstatSync(path, { bigint: true, throwIfNoEntry: false })
    return file && `${file.dev}:${file.ino}:${root}`
  }
  const name = basename(bundle)
  const current = identity(bundle)
  if (existsSync(receipt)) {
    const [last, previous] = readFileSync(receipt, 'utf8').split('\n')
    if (previous === current && last === name) return bundle
    if (
      previous &&
      previous !== current &&
      last.endsWith('.app') &&
      last === basename(last)
    ) {
      const old = join(output, last)
      if (identity(old) === previous) rmSync(old, { recursive: true })
    }
  }
  writeFileSync(receipt, name + '\n' + current)
  return bundle
}

export async function assembleInstalledAppleApp({
  root,
  output,
  runtime,
  toolDirectory,
  sdk,
  mac = {},
  devURL = null,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAppleRuntime>
  toolDirectory: string
  sdk: AppleSDK
  devURL?: URL | null
  mac?: InstalledMacOptions
}) {
  toolDirectory = realpathSync(toolDirectory)
  mkdirSync(output, { recursive: true })
  if (sdk === 'macosx')
    return assembleInstalledMacApp({
      root,
      output,
      runtime,
      toolDirectory,
      options: mac,
      devURL,
      requireRuntimeCapabilities: (graph) =>
        requireRuntimeCapabilities(graph, runtime, false),
    }).then((bundle) => recordBundle(root, bundle))

  const app = await generateIOSApp(root, output, { moduleSource: !devURL })
  const options = app.options.native || undefined
  const manifest = resolveAppleApp(root, options?.app)
  validateIOSAppManifest(manifest)
  const reactNative = options?.reactNative === true
  if (reactNative) {
    if (!runtime.features.includes('reactNative') || !runtime.reactNativeVersion)
      throw new Error(
        'Set native.reactNative to false to use the prebuilt One iOS runtime',
      )
    // the runtime's native sources came from one react-native version, as an
    // installed Nitro add-on links one react-native-nitro-modules version
    const appManifest = resolveReactNativeManifest(
      createRequire(join(root, 'package.json')),
    )
    if (!appManifest)
      throw new Error(
        `Add react-native@${runtime.reactNativeVersion} to build a React Native app`,
      )
    const version = JSON.parse(readFileSync(appManifest, 'utf8')).version
    if (version !== runtime.reactNativeVersion)
      throw new Error(
        `This One release builds React Native ${runtime.reactNativeVersion} apps; the app has react-native@${version}. Add react-native@${runtime.reactNativeVersion}.`,
      )
  } else {
    if (options?.reactNative !== false)
      throw new Error(
        'Set native.reactNative to false to use the prebuilt One iOS runtime',
      )
    if (runtime.features.includes('reactNative'))
      throw new Error(
        'Set native.reactNative to true to use the One React Native iOS runtime',
      )
    if (!runtime.features.includes('plainIOS'))
      throw new Error('This One release cannot build iOS apps without React Native')
  }
  if (manifest.ios.widgets || manifest.ios.backgroundTasks)
    throw new Error('This One runtime has no widget or background task inputs')
  const intentPackages = prepareIOSAppIntentPackages(manifest, root, output)
  const headless = prepareIOSHeadlessServices(manifest, output, 'objc')
  if (headless && app.swiftRoot)
    throw new Error('App Intents require a JavaScript root layout on iOS')
  if (
    headless &&
    !runtime.groupInputs.some((part) => part.requires.includes('oneHeadless'))
  )
    throw new Error(
      'App Intents require a newer One iOS runtime with headless support. Upgrade One and rebuild the app.',
    )
  if (
    headless?.services.includes('OneAppIntents') &&
    !runtime.features.includes('appIntents')
  )
    throw new Error(
      'App Intents require a newer One iOS runtime that can cancel an action. Upgrade One and rebuild the app.',
    )

  const bundle = join(output, manifest.displayName + '.app')
  const binary = join(bundle, manifest.name)
  const target = join(output, 'linked', manifest.name)
  mkdirSync(bundle, { recursive: true })
  const requestedDeployment = manifest.ios.deploymentTarget
  const deploymentTarget =
    requestedDeployment && Number(requestedDeployment) >= Number(runtime.deploymentTarget)
      ? requestedDeployment
      : runtime.deploymentTarget
  const [artwork, graph] = await Promise.all([
    buildIOSArtwork({
      app: manifest,
      root,
      bundle,
      output,
      sdk,
      deploymentTarget,
      toolchainKey: readFileSync(join(runtime.sdkPath, 'SDKSettings.json'), 'utf8'),
      imageTool: runtime.imageTool,
    }),
    bundleCoreApp({
      root,
      entry: app.entry,
      routerRoot: app.routerRoot,
      oneOptions: app.options,
      moduleUpdates: app.moduleUpdates,
      dependencyRoot: toolDirectory,
      output,
      bun: runtime.compiler,
      platform: 'ios',
      compiled: !devURL,
      bundleNativeAssets: runtime.features.includes('bundledAssets'),
      installedServices: runtime.services,
    }),
  ])
  const nitroModules = appleNitroModules(
    root,
    app.options.nativeCompiler,
    graph.nitroPackages,
  )
  const sqlite = reactNative && graph.nativeSQLite
  const {
    groups,
    services,
    deferPhotoServices,
    linksWebGPU,
    linksPhysics,
    linksKtx2,
    linksGameAudio,
    linksRuntimeCss,
    linksDevMenu,
  } = iosAppLinkSet(graph, {
    plainIOS: !reactNative,
    compiled: !devURL,
    headlessServices: headless?.services,
  })
  requireRuntimeCapabilities(graph, runtime, reactNative, services)
  const nativeLinkSet = new Set([
    ...(groups ?? (devURL ? Object.keys(oneLinkSet.groups) : [])),
    ...services,
    ...(headless ? ['oneHeadless'] : []),
    ...(graph.markdown ? ['markdown'] : []),
    ...(graph.drawing ? ['drawing'] : []),
    ...(linksWebGPU ? ['webgpu'] : []),
    ...(linksPhysics ? ['physics'] : []),
    ...(linksKtx2 ? ['ktx2'] : []),
    ...(linksGameAudio ? ['gameAudio'] : []),
  ])
  if (deferPhotoServices) {
    nativeLinkSet.delete('photos')
    nativeLinkSet.add('deferredPhotos')
  }
  copyFileSync(runtime.hostScript, join(bundle, 'host.js'))
  const programOptions = {
    engineObject: runtime.engineObject,
    compiler: runtime.compiler,
    sdk,
    output,
  }
  const bunProgram = devURL
    ? prepareIOSDevProgram({ ...programOptions, globals: runtime.hostScript })
    : graph.aot &&
      prepareIOSAppProgram({
        ...programOptions,
        aot: graph.aot,
        define: {
          'process.env.PEACH_RUNTIME_CSS_COMPILER': JSON.stringify(
            linksRuntimeCss ? '1' : '0',
          ),
          'process.env.PEACH_DEV_MENU': JSON.stringify(linksDevMenu ? '1' : '0'),
        },
      })
  if (!bunProgram) throw new Error('The iOS build produced no AoT graph')
  const optionalInputs: string[] = []
  const deferredInputs = new Map<string, string[]>()
  for (const part of runtime.groupInputs) {
    if (
      !part.requires.every((name) => nativeLinkSet.has(name)) ||
      part.excludes?.some((name) => nativeLinkSet.has(name))
    ) {
      optionalInputs.push(...part.otherwise)
      continue
    }
    if (part.framework) {
      const inputs = deferredInputs.get(part.framework)
      if (inputs) inputs.push(...part.inputs)
      else deferredInputs.set(part.framework, [...part.inputs])
    } else optionalInputs.push(...part.inputs)
  }
  const toolchain = {
    sdk,
    sdkPath: runtime.sdkPath,
    deploymentTarget,
    target: appleTarget(sdk, deploymentTarget),
    optimizeSwift: true,
    debugLines: true,
    async run(command: string, args: string[]) {
      execFileSync(command, args, { stdio: 'inherit' })
    },
  }
  const appPackages = appPackageInputs(process.env.PEACH_HOST_PACKAGES)
  const swiftPackages = iosAppSwiftPackages(graph.swiftPackages, intentPackages)
  const swiftPM = await buildAppleSwiftPMDependencies({
    appRoot: root,
    swiftPackages,
    platform: 'ios',
    sdkPath: runtime.sdkPath,
    target: toolchain.target,
    jobs: availableParallelism(),
  })
  if (swiftPM) {
    appPackages.swiftFlags.push(...swiftPM.swiftFlags)
    appPackages.inputs.push(...swiftPM.headers)
    appPackages.resources.push(...swiftPM.resources)
  }
  const appNative = await compileInstalledAppNative({
    root,
    output,
    runtime,
    toolchain,
    nitroModules,
    headless,
    intentPackages,
    swiftPackages,
    appPackages,
    reactNative,
    reactNativeLibraries: graph.reactNativeLibraries,
    sqlite,
  })
  const deferred = await Promise.all([
    ...[...deferredInputs].map(([name, inputs]) =>
      linkDeferredAppleFramework(toolchain, output, name, [...new Set(inputs)]),
    ),
    ...appNative.deferred,
  ])
  const deferredFrameworks = [
    ...deferred.map(({ framework }) => framework),
    ...(swiftPM?.frameworks ?? []),
  ]
  const sdkLink = await linkInstalledSdkSelection({
    runtime,
    frameworks: graph.oneSdkFrameworks,
    selection: graph.oneSdkSelection,
    toolchain: { ...toolchain, optimizeSwift: !devURL },
    output,
  })
  const linkedFiles = new Set<string>()
  const simulatorInputs =
    sdk === 'iphonesimulator'
      ? simulatorEntitlementLinkFlags(
          output,
          manifest.ios.bundleId,
          iosAppGroups(manifest),
          iosPushEnvironment(manifest),
        )
      : []
  const inputs = [
    ...simulatorInputs,
    ...runtime.inputs,
    ...services.flatMap((name) => runtime.serviceInputs.get(name) ?? []),
    ...optionalInputs,
    ...new Set(
      deferred.flatMap(({ exports }) =>
        exports.map((name) => '-Wl,-exported_symbol,' + name),
      ),
    ),
    ...sdkLink.inputs,
    ...sdkLink.generated,
    ...appNative.objects,
    ...appNative.linkFlags,
    ...(swiftPM?.objects ?? []),
    ...(swiftPM?.linkFlags ?? []),
    ...appPackages.linkFlags.filter(
      (flag) => ![...appPackages.deferredSwiftPackages.values()].flat().includes(flag),
    ),
  ].filter((input) => {
    if (sqlite && input === '-lsqlite3') return false
    if (!isAbsolute(input)) return true
    if (linkedFiles.has(input)) return false
    linkedFiles.add(input)
    return true
  })
  let linkKey: string | undefined
  // the runtime verifies the shipped inputs. app-owned linker flags can introduce
  // dependencies outside it.
  if (
    sdk === 'iphonesimulator' &&
    !devURL &&
    graph.aot &&
    !deferred.length &&
    !appNative.objects.length &&
    !appNative.linkFlags.length &&
    !appPackages.linkFlags.length &&
    !swiftPM &&
    !process.env.LIBRARY_PATH
  ) {
    const hash = createHash('sha256').update(
      JSON.stringify([
        toolDirectory,
        runtime.sdkPath,
        runtime.consumerToolchain,
        runtime.files,
        deploymentTarget,
        inputs,
      ]),
    )
    for (const file of [
      bunProgram.program,
      ...sdkLink.generated,
      join(dirname(graph.aot.entry), 'aot-source-maps.json'),
      ...simulatorInputs.filter(isAbsolute),
    ])
      hash.update(createHash('sha256').update(readFileSync(file)).digest())
    linkKey = hash.digest('hex')
  }
  const reusable = linkKey !== undefined && hasIOSAppLink(bundle, output, binary, linkKey)
  if (!reusable) {
    linkAppleProgram({
      sdk,
      sdkPath: runtime.sdkPath,
      deploymentTarget,
      inputs,
      program: bunProgram.program,
      binary: target,
    })
    checkDeferredFrameworkBindings(target, deferredFrameworks)
  }
  await finishIOSApp({
    bundle,
    binary,
    target: reusable ? undefined : target,
    output,
    sdk,
    sdkPath: runtime.sdkPath,
    iosDeploymentTarget: deploymentTarget,
    manifest,
    oneApp: app,
    headless,
    intentPackages,
    devURL,
    react: true,
    compiled: !devURL,
    bunProgram,
    hostProjectRoot: root,
    artwork,
    resources: appPackages.resources,
    replaceResources: [],
    nativeAssets: graph.nativeAssets,
    deferredFrameworks,
    aot: graph.aot,
    moduleContract: graph.moduleContract,
    linksWebGPU,
    linkKey,
  })
  return recordBundle(root, bundle)
}

function requireRuntimeCapabilities(
  graph: Awaited<ReturnType<typeof bundleCoreApp>>,
  runtime: ReturnType<typeof readAppleRuntime>,
  reactNative: boolean,
  selectedServices: readonly string[] = graph.oneServices,
) {
  const sdkFrameworks = graph.oneSdkFrameworks.filter(
    (framework) =>
      !runtime.sdkFrameworks.includes(framework) && !(framework in runtime.sdkSources),
  )
  const services = selectedServices.filter(
    (service) => !runtime.services.includes(service),
  )
  const features = [
    ...(graph.nativeModules ? ['nativeModules'] : []),
    ...(graph.markdown ? ['markdown'] : []),
    ...(graph.drawing ? ['drawing'] : []),
    ...(graph.oneLinkSet?.physics ? ['physics'] : []),
    ...(graph.oneLinkSet?.gameAudio ? ['gameAudio'] : []),
    ...(graph.nativeSQLite && !reactNative ? ['SQLite'] : []),
    ...(graph.guestPreview ? ['guest preview'] : []),
    ...(graph.nitroImage || graph.nitroWebImage ? ['Nitro image'] : []),
    ...(graph.posthogPackages.length ? ['PostHog'] : []),
  ].filter((feature) => !runtime.features.includes(feature))
  const unavailable = [...sdkFrameworks, ...services, ...features]
  if (unavailable.length)
    throw new Error('The installed One runtime is missing: ' + unavailable.join(', '))
}
