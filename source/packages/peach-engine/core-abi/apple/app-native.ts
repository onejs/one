import { execFileSync } from 'node:child_process'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, join } from 'node:path'
import {
  swiftPackageCompileFlags,
  writeSwiftPackageArtifacts,
} from '../../../one-bundler/src/nativeSourceContract'
import {
  linkedNitroVersion,
  requireNitroGenerator,
} from '../../../one-native-engine/src/serviceGraph'
import { appSwiftCompileFlags, type appPackageInputs } from '../build/app-inputs'
import { deferredNitroSources } from '../build/deferred-nitro'
import { swiftModule, type SwiftToolchain } from '../build/swift-module'
import { createObjectCompiler } from '../closure/objectCompiler'
import {
  type appleNitroModules,
  nitroPackageInputs,
  sqliteBuildInputs,
} from '../native/nitro-build'
import { linkDeferredAppleFramework } from './deferred-framework'
import { podInputs } from './nitro-pods'
import type {
  prepareIOSAppIntentPackages,
  prepareIOSHeadlessServices,
} from '../../../one-v3/src/build/ios/iosAppShell'
import type { readAppleRuntime } from './runtime'

// app-owned Swift and Nitro sources, compiled against the installed runtime's kit
// exactly as the source build compiles them against One's services module
export async function compileInstalledAppNative({
  root,
  output,
  runtime,
  toolchain,
  nitroModules,
  headless,
  intentPackages,
  swiftPackages,
  appPackages,
  reactNative = false,
  reactNativeLibraries = [],
  sqlite = false,
}: {
  root: string
  output: string
  runtime: Pick<ReturnType<typeof readAppleRuntime>, 'compileKit' | 'consumerCompileKit'>
  toolchain: SwiftToolchain & { deploymentTarget: string }
  nitroModules: ReturnType<typeof appleNitroModules>
  headless?: ReturnType<typeof prepareIOSHeadlessServices>
  intentPackages?: ReturnType<typeof prepareIOSAppIntentPackages>
  swiftPackages: readonly string[]
  appPackages: ReturnType<typeof appPackageInputs>
  reactNative?: boolean
  reactNativeLibraries?: readonly string[]
  sqlite?: boolean
}) {
  const objects: string[] = []
  const linkFlags: string[] = []
  const deferred: Array<Promise<Awaited<ReturnType<typeof linkDeferredAppleFramework>>>> =
    []
  const hasModules =
    nitroModules.size || swiftPackages.length || reactNativeLibraries.length || sqlite
  if (!headless && !hasModules) return { objects, linkFlags, deferred }
  const kit = hasModules ? runtime.consumerCompileKit() : runtime.compileKit
  if (!kit) throw new Error('Install a One iOS runtime that compiles app native modules')
  const work = join(output, 'app-native')
  mkdirSync(work, { recursive: true })
  if (headless) {
    // The compiled kit exposes the coordinator through Objective-C. Its
    // partitioned Swift implementation has no importable module interface.
    const controls = join(kit.directory, 'PeachOneControls-Swift.h')
    if (!readFileSync(controls, 'utf8').includes('beginWithIdentifier:'))
      throw new Error(
        'App Intents require a newer One iOS runtime that can cancel an action. Upgrade One and rebuild the app.',
      )
    const bridge = join(work, 'OneAppIntentsBridge.h')
    writeFileSync(
      bridge,
      `#import "PeachOneControls-Swift.h"
static inline void OneRegisterIntentHost(void (^ _Nonnull start)(void)) {
  [[OneAppIntentsCoordinator shared] registerWithStartHost:start];
}
static inline NSString * _Nonnull OneBeginIntent(NSString * _Nonnull identifier, NSString * _Nullable text,
    void (^ _Nonnull finish)(NSString * _Nullable, NSError * _Nullable)) {
  return [[OneAppIntentsCoordinator shared] beginWithIdentifier:identifier text:text timeout:0 completion:finish];
}
static inline void OneCancelIntent(NSString * _Nonnull execution) {
  [[OneAppIntentsCoordinator shared] cancelExecution:execution];
}
`,
    )
    objects.push(
      await swiftModule(
        toolchain,
        work,
        'PeachApp',
        headless.sources,
        [
          '-import-objc-header',
          bridge,
          '-Xcc',
          '-I' + kit.directory,
          ...(headless.intent?.flags ?? []),
        ],
        [bridge, controls, ...(headless.intent ? [headless.intent.protocolList] : [])],
      ),
    )
  }
  if (!hasModules) return { objects, linkFlags, deferred }
  const compiler = execFileSync('xcrun', ['--sdk', toolchain.sdk, '-f', 'clang++'], {
    encoding: 'utf8',
  }).trim()
  const compileObject = createObjectCompiler({
    output: work,
    repo: root,
    mode: toolchain.sdk,
    compiler,
    version: execFileSync(compiler, ['--version'], { encoding: 'utf8' }),
    run: toolchain.run,
  })
  const base = [
    '-target',
    toolchain.target,
    '-isysroot',
    toolchain.sdkPath,
    '-std=c++20',
    '-O2',
    '-DNDEBUG',
  ]
  const compile = (source: string, object: string, flags: readonly string[]) =>
    compileObject(source, object, base, [...flags])
  const nitroIncludes = join(kit.directory, 'nitro-include')
  const nitroVersion = linkedNitroVersion(nitroIncludes)
  const pods = await podInputs([...nitroModules.keys()], reactNativeLibraries, work)
  await Promise.all(
    pods.sources.map(async ({ file, flags }, index) => {
      const object = join(work, `pod-${index}-${basename(file)}.o`)
      objects.push(object)
      // a pod's own spec chooses each file's language
      await compileObject(
        file,
        object,
        base.filter((flag) => !flag.startsWith('-std=')),
        // react native libraries include <React/...> and yoga from the kit
        [
          ...flags,
          '-I' + nitroIncludes,
          '-I' + join(kit.directory, 'node_modules/react-native/ReactCommon/yoga'),
        ],
      )
    }),
  )
  linkFlags.push(...pods.linkFlags)
  // op-sqlite's podspec branches on its package.json options, so it compiles as a
  // source build compiles it, with its bundled sqlite3.c
  if (sqlite) {
    const sql = sqliteBuildInputs(root, true)
    const sources = [
      ...sql.sources.map((file) => ({
        file,
        flags: [...kit.nativeFlags, '-I' + nitroIncludes, ...sql.flags],
      })),
      {
        file: sql.cSource,
        flags: [
          ...sql.flags.filter((flag) => !flag.startsWith('-std=')),
          '-x',
          'c',
          '-std=c11',
        ],
      },
    ]
    await Promise.all(
      sources.map(({ file, flags }, index) => {
        const object = join(work, `sqlite-${index}-${basename(file)}.o`)
        objects.push(object)
        return compileObject(
          file,
          object,
          base.filter((flag) => !flag.startsWith('-std=')),
          flags,
        )
      }),
    )
  }
  const modules = new Set<string>()
  for (const [directory, options] of nitroModules) {
    if (options.swiftPackage)
      throw new Error('This One runtime has no Swift package for ' + options.path)
    if (options.checkGenerator) requireNitroGenerator(directory, nitroVersion)
    const inputs = nitroPackageInputs(
      directory,
      work,
      kit.directory,
      [...kit.nativeFlags],
      reactNative,
    )
    const { module } = inputs
    if (modules.has(module)) throw new Error(`duplicate Nitro module ${module}`)
    modules.add(module)
    const registration = join(
      directory,
      'nitrogen/generated/ios',
      module + 'Autolinking.mm',
    )
    const deferredSources = inputs.swiftSources.some((source) =>
      /^import StoreKit\b/m.test(readFileSync(source, 'utf8')),
    )
      ? deferredNitroSources(work, module, registration)
      : undefined
    const bridgeHeader = join(work, module + 'Bridge.h')
    writeFileSync(
      bridgeHeader,
      `#import <UIKit/UIKit.h>\n#include ${JSON.stringify(inputs.bridgeHeader)}\n`,
    )
    const moduleObjects = [
      await swiftModule(
        toolchain,
        work,
        module,
        inputs.swiftSources,
        [
          ...inputs.swiftFlags,
          ...pods.includes.flatMap((include) => ['-Xcc', '-I' + include]),
          ...(options.debug ? ['-D', 'DEBUG'] : []),
          '-import-objc-header',
          bridgeHeader,
        ],
        [inputs.bridgeHeader],
      ),
    ]
    await Promise.all(
      inputs.sources.map(async (source, index) => {
        const object = join(work, `nitro-${module}-${index}.o`)
        moduleObjects.push(object)
        await compile(
          deferredSources && source === registration ? deferredSources.factory : source,
          object,
          [
            ...inputs.flags,
            '-I' + work,
            ...pods.includes.map((include) => '-I' + include),
            '-I' + nitroIncludes,
            '-include',
            'UIKit/UIKit.h',
          ],
        )
      }),
    )
    if (deferredSources) {
      deferred.push(
        linkDeferredAppleFramework(toolchain, work, module, [
          ...moduleObjects,
          ...inputs.linkFlags,
        ]),
      )
      const registry = join(work, `nitro-${module}-registry.o`)
      await compile(deferredSources.registry, registry, ['-fobjc-arc', ...inputs.flags])
      objects.push(registry)
    } else {
      objects.push(...moduleObjects)
      linkFlags.push(...inputs.linkFlags)
    }
  }
  const swiftFlags = appSwiftCompileFlags(kit, appPackages, swiftPackages.length > 0)
  const swiftInputs = [...kit.headers, ...appPackages.inputs]
  const packageIds = new Set<string>()
  for (const directory of swiftPackages) {
    const { packageId, defaultViewFiles, files, glue } = writeSwiftPackageArtifacts(
      directory,
      'ios',
    )
    // a package of App Intents may reach JavaScript only through One.AppIntents
    const intents = intentPackages?.packages.get(packageId)
    if (defaultViewFiles.length || (!glue && !intents))
      throw new Error(
        'iOS Swift source packages must export a typed view or command: ' + directory,
      )
    if (packageIds.has(packageId)) throw new Error('Duplicate Swift package ' + packageId)
    packageIds.add(packageId)
    const sources = Object.keys(files).map((name) => join(directory, name))
    if (glue) {
      const source = join(work, packageId + 'NativeSource.swift')
      writeFileSync(source, glue)
      sources.push(source)
    }
    const framework = 'OneSwiftPackage_' + packageId
    const object = await swiftModule(
      toolchain,
      work,
      framework,
      sources,
      [...swiftFlags, ...swiftPackageCompileFlags(directory), ...(intents?.flags ?? [])],
      [...swiftInputs, ...(intents ? [intentPackages!.protocolList] : [])],
    )
    if (intents) intents.sources = sources
    const packageLinkFlags = appPackages.deferredSwiftPackages.get(packageId)
    // the system finds an intent's type in the app executable before any
    // deferred framework has loaded
    if (packageLinkFlags && intents)
      throw new Error(
        `The App Intents package ${packageId} cannot link as a deferred framework`,
      )
    if (packageLinkFlags)
      deferred.push(
        linkDeferredAppleFramework(toolchain, work, framework, [
          object,
          ...packageLinkFlags,
        ]),
      )
    else objects.push(object)
  }
  return { objects, linkFlags, deferred }
}
