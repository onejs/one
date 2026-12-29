import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import {
  cLinkageSwiftFlags,
  writeCLinkageModules,
} from '../../../one-v3/native/apple/sdk-generator/c-linkage'
import { frameworkFlag } from '../../../one-v3/native/apple/sdk-generator/target'
import {
  swiftCompilerFlags,
  swiftSDKConditions,
  type SwiftToolchain,
} from './swift-module'

// compiles generated SDK tables, one object per source, into `directory`
export async function compileSdkSources({
  toolchain,
  directory,
  runtime,
  sources,
  frameworks,
  jobs,
  flags = [],
}: {
  toolchain: SwiftToolchain
  directory: string
  /** OneSDKRuntime.swift */
  runtime: string
  sources: readonly { name: string; source: string }[]
  frameworks: readonly string[]
  jobs: number
  flags?: readonly string[]
}) {
  const swiftFlags = swiftCompilerFlags(toolchain, '-Osize')
  const modules = join(directory, 'runtime')
  const sourceDirectory = join(directory, 'sources')
  mkdirSync(modules, { recursive: true })
  mkdirSync(sourceDirectory, { recursive: true })
  // the alias exposes only the SDK runtime API during compilation.
  // the full controls module already provides those symbols at link time.
  // c++ interop collapses distinct objc option sets with the same swift name.
  await toolchain.run('xcrun', [
    ...swiftFlags,
    '-module-name',
    'PeachOneControls',
    '-emit-module',
    '-emit-module-path',
    join(modules, 'PeachOneControls.swiftmodule'),
    runtime,
  ])
  const outputMap: Record<string, { object: string }> = {}
  const sdkConditions = swiftSDKConditions(
    readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8'),
  )
  const conditions = new Set(frameworks.map(frameworkFlag))
  for (const { name, source } of sources) {
    const path = join(sourceDirectory, name)
    writeFileSync(path, source)
    outputMap[path] = { object: join(directory, name + '.o') }
    for (const condition of sdkConditions(source)) conditions.add(condition)
  }
  const outputFileMap = join(directory, 'output-file-map.json')
  writeFileSync(outputFileMap, JSON.stringify(outputMap))
  const moduleMap = writeCLinkageModules(
    join(directory, 'sdk-support'),
    toolchain.sdkPath,
  )
  await toolchain.run('xcrun', [
    ...swiftFlags,
    '-no-whole-module-optimization',
    '-enable-batch-mode',
    '-j',
    String(jobs),
    '-module-name',
    'OneSDKBindings',
    '-module-cache-path',
    join(directory, 'swift-module-cache'),
    '-output-file-map',
    outputFileMap,
    '-emit-object',
    '-I',
    modules,
    '-module-alias',
    'One=PeachOneControls',
    ...cLinkageSwiftFlags(moduleMap, toolchain.sdkPath),
    ...[...conditions].sort().flatMap((condition) => ['-D', condition]),
    ...flags,
    ...Object.keys(outputMap),
  ])
}
