import { copyFileSync, cpSync, mkdirSync, rmSync } from 'node:fs'
import { basename, isAbsolute, join, resolve } from 'node:path'
import { resolveAppleApp } from '@one/bundler/project-options'
import { bundleCoreApp } from '@one/native-engine/bundle-app'
import { generateMacOSApp } from '../../../one-v3/src/build/iosApp'
import { appPackageInputs, applePackageInputs } from '../build/app-inputs'
import { assembleMacOSApp, prepareMacOSLink } from '../macos/assemble'
import { macCoreCompiler } from '../macos/compiler'
import { distributeMacApp, macReleaseOptions } from '../macos/distribute'
import { compileMacNitroPackages } from '../macos/nitro-packages'
import {
  buildMacSwiftPackageDylib,
  macSwiftPackageSources,
} from '../macos/swift-packages'
import { appleNitroModules } from '../native/nitro-build'
import { frameworkHostImports } from './deferred-framework'
import type { readAppleRuntime } from './runtime'

export type InstalledMacOptions = {
  signingIdentity?: string
  provisioningProfile?: string
  entitlements?: string
  version?: string
  buildNumber?: string
  updateFeed?: string
  packageOnly?: boolean
}

export async function assembleInstalledMacApp({
  root,
  output,
  runtime,
  toolDirectory,
  options,
  devURL,
  requireRuntimeCapabilities,
}: {
  root: string
  output: string
  runtime: ReturnType<typeof readAppleRuntime>
  toolDirectory: string
  options: InstalledMacOptions
  devURL: URL | null
  requireRuntimeCapabilities: (graph: Awaited<ReturnType<typeof bundleCoreApp>>) => void
}) {
  const signingIdentity = options.signingIdentity ?? '-'
  const release = macReleaseOptions(
    options.version,
    options.buildNumber,
    options.updateFeed,
    false,
  )
  if (options.packageOnly && !release)
    throw new Error('--package-only requires --version, --build-number and --update-feed')
  if (release && signingIdentity === '-')
    throw new Error('Mac distribution requires a Developer ID Application identity')
  const app = await generateMacOSApp(root, output)
  if (app.nativeRoutePackage && !runtime.features.includes('Swift route roots'))
    throw new Error('This One runtime does not support Swift root layouts on macOS')
  const manifest = resolveAppleApp(
    root,
    app.options.native ? app.options.native.app : undefined,
  )
  if (!runtime.imageTool)
    throw new Error('This One runtime is missing the macOS image preparation tool')
  const graph = await bundleCoreApp({
    root,
    entry: app.entry,
    routerRoot: app.routerRoot,
    oneOptions: app.options,
    plugins: [macCoreCompiler(toolDirectory, toolDirectory, runtime.sdkFacades)],
    dependencyRoot: toolDirectory,
    output,
    bun: runtime.compiler,
    platform: 'macos',
    compiled: !devURL,
    installedServices: runtime.services,
  })
  const nitroModules = appleNitroModules(
    root,
    app.options.nativeCompiler,
    graph.nitroPackages,
  )
  if (nitroModules.size || graph.swiftPackages.length)
    runtime.requireCompileKitToolchain()
  requireRuntimeCapabilities(graph)
  const kit = runtime.compileKit
  if (!runtime.swiftPackageLibrary || !kit)
    throw new Error('This One release is missing macOS Swift package support')
  const link = prepareMacOSLink({
    output,
    aot: graph.aot,
    bunCompiler: runtime.compiler,
    engineObject: runtime.engineObject,
    sdkPath: runtime.sdkPath,
    development: devURL !== null,
    keepNames: !release,
  })
  const nitroInputs = await compileMacNitroPackages(
    nitroModules,
    root,
    output,
    kit.directory,
    runtime.sdkPath,
    runtime.deploymentTarget,
  )
  const appPackages = appPackageInputs(process.env.PEACH_HOST_PACKAGES)
  const applePackages = applePackageInputs(graph.applePackages, 'macosx')
  const appResources = [...appPackages.resources, ...applePackages.resources]
  const claimed = new Set([...appPackages.deferredSwiftPackages.values()].flat())
  // a package without its own inputs links every input no other package claims
  const sharedLinkFlags = appPackages.linkFlags.filter(
    (flag) => !isAbsolute(flag) || !claimed.has(flag),
  )
  const packageOutput = join(output, 'swift-packages')
  mkdirSync(packageOutput, { recursive: true })
  // the host dlopens the package host by this name
  const support = join(packageOutput, 'OneSwiftPackages.dylib')
  copyFileSync(runtime.swiftPackageLibrary, support)
  const swiftPackages = macSwiftPackageSources(graph.swiftPackages, output)
  const packageDylibs = [...swiftPackages.packages].map(([packageId, sources]) =>
    buildMacSwiftPackageDylib({
      output: packageOutput,
      deploymentTarget: runtime.deploymentTarget,
      sdk: runtime.sdkPath,
      name: 'OneSwiftPackage_' + packageId,
      sources,
      support: { library: support, modules: kit.directory },
      hasAppPackages: false,
      swiftFlags: [...appPackages.swiftFlags, ...swiftPackages.flags.get(packageId)!],
      linkFlags: appPackages.deferredSwiftPackages.get(packageId) ?? sharedLinkFlags,
    }),
  )
  const resources = join(output, 'app-resources')
  rmSync(resources, { recursive: true, force: true })
  for (const resource of appResources)
    cpSync(resolve(resource), join(resources, basename(resource)), {
      recursive: true,
    })
  const appName = manifest.displayName
  const urlSchemes = [
    ...new Set([manifest.scheme ?? [], app.options.router?.linking?.scheme ?? []].flat()),
  ]
  const bundle = assembleMacOSApp({
    output,
    deploymentTarget: runtime.deploymentTarget,
    appName,
    bundleId: manifest.ios.bundleId,
    notifications: manifest.notifications,
    calendar: manifest.calendar,
    audio: manifest.audio,
    faceUsage: manifest.ios.faceIdUsageDescription,
    trackingUsage: manifest.ios.infoPlist?.NSUserTrackingUsageDescription,
    cameraUsage: manifest.imagePicker?.camera,
    speech: manifest.speech,
    urlSchemes,
    icon: manifest.icon,
    imageTool: runtime.imageTool,
    projectRoot: root,
    nativeRoutePackage: app.nativeRoutePackage,
    signingIdentity,
    provisioningProfile: options.provisioningProfile,
    entitlements: options.entitlements
      ? resolve(options.entitlements)
      : join(import.meta.dirname, '../macos/One.entitlements'),
    extraResources: appResources.length ? resources : undefined,
    nativeAssets: graph.nativeAssets,
    devURL,
    link,
    hostScript: runtime.hostScript,
    inputs: [
      ...runtime.inputs,
      ...nitroInputs,
      ...applePackages.linkFlags,
      ...new Set(
        applePackages.frameworks.flatMap((framework) =>
          frameworkHostImports(framework).map((name) => '-Wl,-exported_symbol,' + name),
        ),
      ),
    ],
    swiftDylibs: [
      support,
      ...packageDylibs,
      ...appPackages.linkFlags.filter(
        (flag) => isAbsolute(flag) && flag.endsWith('.dylib'),
      ),
    ],
    frameworks: applePackages.frameworks,
    release,
  })
  if (release)
    distributeMacApp(bundle, appName, signingIdentity, release, options.packageOnly)
  return bundle
}
