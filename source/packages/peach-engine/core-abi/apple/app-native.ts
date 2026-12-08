import { execFileSync } from 'node:child_process'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { writeSwiftPackageArtifacts } from '../../../one-bundler/src/nativeSourceContract'
import { appSwiftCompileFlags, type appPackageInputs } from '../build/app-inputs'
import { deferredNitroSources } from '../build/deferred-nitro'
import { swiftModule, type SwiftToolchain } from '../build/swift-module'
import { createObjectCompiler } from '../closure/objectCompiler'
import { nitroPackageInputs } from '../native/nitro-build'
import { linkDeferredAppleFramework } from './deferred-framework'
import type { AppleCompileKit } from './runtime'

type NitroModuleOption = string | { path: string; debug?: boolean; swiftPackage?: string }

// app-owned Swift and Nitro sources, compiled against the installed runtime's kit
// exactly as the source build compiles them against One's services module
export async function compileInstalledAppNative({
  root,
  output,
  kit,
  toolchain,
  nitroModules,
  swiftPackages,
  appPackages,
}: {
  root: string
  output: string
  kit: AppleCompileKit | undefined
  toolchain: SwiftToolchain & { deploymentTarget: string }
  nitroModules: readonly NitroModuleOption[]
  swiftPackages: readonly string[]
  appPackages: ReturnType<typeof appPackageInputs>
}) {
  const objects: string[] = []
  const linkFlags: string[] = []
  const deferred: Array<Promise<Awaited<ReturnType<typeof linkDeferredAppleFramework>>>> =
    []
  if (!nitroModules.length && !swiftPackages.length)
    return { objects, linkFlags, deferred }
  if (!kit) throw new Error('Install a One iOS runtime that compiles app native modules')
  const work = join(output, 'app-native')
  mkdirSync(work, { recursive: true })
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
  const modules = new Set<string>()
  for (const entry of nitroModules) {
    const options = typeof entry === 'string' ? { path: entry } : entry
    if (options.swiftPackage)
      throw new Error('This One runtime has no Swift package for ' + options.path)
    const inputs = nitroPackageInputs(
      resolve(root, options.path),
      work,
      kit.directory,
      [...kit.nativeFlags],
      false,
    )
    const { module } = inputs
    if (modules.has(module)) throw new Error(`duplicate Nitro module ${module}`)
    modules.add(module)
    const registration = join(
      resolve(root, options.path),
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
          [...inputs.flags, '-I' + nitroIncludes, '-include', 'UIKit/UIKit.h'],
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
  const appSwift: string[] = []
  const packageIds = new Set<string>()
  for (const directory of swiftPackages) {
    const { packageId, defaultViewFiles, files, glue } = writeSwiftPackageArtifacts(
      directory,
      'ios',
    )
    if (defaultViewFiles.length || !glue)
      throw new Error(
        'iOS Swift source packages must export a typed view or command: ' + directory,
      )
    if (packageIds.has(packageId)) throw new Error('Duplicate Swift package ' + packageId)
    packageIds.add(packageId)
    const source = join(work, packageId + 'NativeSource.swift')
    writeFileSync(source, glue)
    const sources = [...Object.keys(files).map((name) => join(directory, name)), source]
    const packageLinkFlags = appPackages.deferredSwiftPackages.get(packageId)
    if (!packageLinkFlags) {
      appSwift.push(...sources)
      continue
    }
    const framework = 'OneSwiftPackage_' + packageId
    const object = await swiftModule(
      toolchain,
      work,
      framework,
      sources,
      swiftFlags,
      swiftInputs,
    )
    deferred.push(
      linkDeferredAppleFramework(toolchain, work, framework, [
        object,
        ...packageLinkFlags,
      ]),
    )
  }
  if (appSwift.length)
    objects.push(
      await swiftModule(toolchain, work, 'PeachApp', appSwift, swiftFlags, swiftInputs),
    )
  return { objects, linkFlags, deferred }
}
