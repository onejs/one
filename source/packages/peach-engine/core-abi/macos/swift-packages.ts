import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync } from 'node:fs'
import { dirname, isAbsolute, join, resolve } from 'node:path'
import {
  swiftPackageCompileFlags,
  writeSwiftPackageArtifacts,
} from '../../../one-bundler/src/nativeSourceContract'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { cppChecks } from '../build/cpp-checks'
import { minimumMacOS } from './assemble'
import type { NativeBundleOptions } from '../native/bundle-options'

const here = import.meta.dirname

// the package host every app Swift package dylib links against
export const macSwiftPackageHostSources = [
  join(oneNativeSources.apple, 'ios/OneSwiftPackage.swift'),
  join(oneNativeSources.apple, 'ios/OneNativeSourceDispatch.swift'),
  join(oneNativeSources.apple, 'ios/NativeSource/OneNativeSourceEvents.swift'),
  join(here, 'PeachMacSwiftHost.swift'),
]

export function macSwiftPackageSources(directories: readonly string[], output: string) {
  const packages = new Map<string, string[]>()
  const flags = new Map<string, string[]>()
  if (directories.length) {
    const swiftGlue = join(output, 'swift-packages')
    mkdirSync(swiftGlue, { recursive: true })
    for (const directory of directories) {
      const { packageId, files, glue, defaultViewFiles } = writeSwiftPackageArtifacts(
        directory,
        'macos',
      )
      if (defaultViewFiles.length || !glue)
        throw new Error(
          'Mac Swift source packages must export a typed view or command: ' + directory,
        )
      if (packages.has(packageId)) throw new Error('Duplicate Swift package ' + packageId)
      const source = join(swiftGlue, packageId + 'NativeSource.swift')
      writeFileSync(source, glue)
      packages.set(packageId, [
        ...Object.keys(files).map((name) => join(directory, name)),
        source,
      ])
      flags.set(packageId, swiftPackageCompileFlags(directory))
    }
  }
  return {
    sources: directories.length ? macSwiftPackageHostSources : [],
    packages,
    flags,
  }
}

export function macOSSwiftFlags(inputs: NativeBundleOptions['macOSSwift']) {
  return {
    swiftFlags: (inputs?.includes ?? []).flatMap((directory) => ['-I', directory]),
    linkFlags: [
      ...(inputs?.staticLibraries ?? []),
      ...(inputs?.dynamicLibraries ?? []),
      ...(inputs?.frameworks ?? []).flatMap((name) => ['-framework', name]),
    ],
  }
}

export function buildMacSwiftPackageDylib({
  output,
  deploymentTarget = minimumMacOS,
  sdk,
  sources,
  name = 'OneSwiftPackages',
  support,
  emitModule,
  controlHeader,
  hasAppPackages,
  swiftFlags = [],
  linkFlags = [],
  debug = false,
}: {
  output: string
  deploymentTarget?: string
  sdk: string
  sources: readonly string[]
  name?: string
  // the package host dylib and the directory holding its OneSwiftPackages.swiftmodule
  support?: { library: string; modules: string }
  // the directory that receives this dylib's .swiftmodule
  emitModule?: string
  controlHeader?: string
  hasAppPackages: boolean
  swiftFlags?: readonly string[]
  linkFlags?: readonly string[]
  debug?: boolean
}) {
  const eventsHeader = join(here, 'PeachMacSwiftEvents.h')
  const eventsSource = join(here, 'PeachMacSwiftEvents.mm')
  const headers = [
    ...(controlHeader ? [controlHeader] : []),
    ...(hasAppPackages ? [eventsHeader] : []),
  ]
  const bridge = join(output, name + 'Bridge.h')
  const object = join(output, name + '.o')
  const dylib = join(output, name + '.dylib')
  const module = emitModule && join(emitModule, name + '.swiftmodule')
  if (headers.length)
    writeFileSync(bridge, headers.map((file) => '#import "' + file + '"\n').join(''))
  const target = 'arm64-apple-macos' + deploymentTarget
  const hash = createHash('sha256')
    .update(sdk)
    .update(target)
    .update(readFileSync(import.meta.path))
  hash.update(JSON.stringify({ swiftFlags, linkFlags, debug, module }))
  const files = [
    ...(headers.length ? [bridge] : []),
    ...sources,
    ...headers,
    ...(hasAppPackages ? [eventsSource] : []),
    ...linkFlags.filter((flag) => isAbsolute(flag) && statSync(flag).isFile()),
    ...(support
      ? [support.library, join(support.modules, 'OneSwiftPackages.swiftmodule')]
      : []),
  ]
  for (const file of files) {
    hash.update(file)
    hash.update(readFileSync(file))
  }
  const identity = hash.digest('hex')
  if (
    existsSync(dylib) &&
    (!module || existsSync(module)) &&
    existsSync(dylib + '.inputs') &&
    readFileSync(dylib + '.inputs', 'utf8') === identity
  )
    return dylib

  // runner-toolchain-platform: darwin
  const run = (args: string[]) => execFileSync('xcrun', args, { stdio: 'inherit' })
  if (module) mkdirSync(dirname(module), { recursive: true })
  run([
    'swiftc',
    '-working-directory',
    output,
    '-sdk',
    sdk,
    '-target',
    target,
    '-O',
    '-whole-module-optimization',
    '-parse-as-library',
    '-module-name',
    name,
    ...(module ? ['-emit-module', '-emit-module-path', module] : []),
    ...(support
      ? [
          '-I',
          support.modules,
          '-Xfrontend',
          '-import-module',
          '-Xfrontend',
          'OneSwiftPackages',
        ]
      : []),
    ...(headers.length ? ['-import-objc-header', bridge] : []),
    '-Xcc',
    '-I' + here,
    ...(controlHeader ? ['-Xcc', '-I' + dirname(controlHeader)] : []),
    ...swiftFlags,
    '-emit-object',
    ...sources,
    '-o',
    object,
  ])
  const objects = [object]
  if (hasAppPackages) {
    const eventsObject = join(output, 'PeachMacSwiftEvents.o')
    run([
      'clang++',
      '-std=c++20',
      ...cppChecks(debug),
      '-O2',
      '-DNDEBUG',
      '-fobjc-arc',
      '-mmacosx-version-min=' + deploymentTarget,
      '-c',
      eventsSource,
      '-o',
      eventsObject,
    ])
    objects.push(eventsObject)
  }
  const swiftToolchainLib = resolve(
    // runner-toolchain-platform: darwin
    execFileSync('xcrun', ['--sdk', 'macosx', '-f', 'swiftc'], {
      encoding: 'utf8',
    }).trim(),
    '../../lib/swift/macosx',
  )
  run([
    '--sdk',
    'macosx',
    'clang++',
    '-target',
    target,
    '-dynamiclib',
    '-Wl,-dead_strip',
    '-Wl,-dead_strip_dylibs',
    '-install_name',
    '@rpath/' + name + '.dylib',
    '-Wl,-rpath,@loader_path',
    '-Wl,-rpath,/usr/lib/swift',
    '-L' + join(sdk, 'usr/lib/swift'),
    '-L' + swiftToolchainLib,
    ...objects,
    ...(support ? [support.library] : []),
    ...[
      'AppKit',
      'AVFoundation',
      'FoundationModels',
      'ImageIO',
      'Speech',
      'SwiftUI',
      'UniformTypeIdentifiers',
      'Foundation',
      'CoreGraphics',
      'QuartzCore',
      'Metal',
    ].flatMap((name) => ['-framework', name]),
    ...linkFlags,
    '-o',
    dylib,
  ])
  writeFileSync(dylib + '.inputs', identity)
  return dylib
}
