import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { generateAppSdkLinkParts } from '../../../one-v3/native/apple/sdk-generator/app'
import { shardOneSDKBindingSource } from '../../../peach-globals/build/one-sdk-shard'
import { iosFleetObjects } from './ios-fleet-objects'
import { oneSdkInputs } from './one-sdk'
import { storedModule } from './store'
import {
  swiftCompilerFlags,
  swiftModule,
  swiftSDKConditions,
  type SwiftToolchain,
} from './swift-module'
import type { SdkLinkSelection } from '../../../one-v3/native/apple/sdk-generator/app'
import type { IOSRuntimeSDKSelectionPart } from '../apple/runtime'

export async function oneIosRuntimeSdkBindings(
  toolchain: SwiftToolchain,
  slots: number,
  frameworks: string[],
) {
  const sdk = await oneSdkInputs(frameworks, undefined)
  if (!sdk) return []
  const sourceParts = await generateAppSdkLinkParts(frameworks)
  const sources = sourceParts.flatMap(({ name, source }) =>
    source === undefined ? [] : shardOneSDKBindingSource(name, source),
  )
  const selected = await compileIosSdkBindings(toolchain, slots, sdk, sources)
  return sourceParts.map<IOSRuntimeSDKSelectionPart>(({ name, source, ...part }) => {
    const inputs =
      source === undefined
        ? []
        : selected.get(name.slice('OneSDK_'.length, -'.swift'.length))
    if (!inputs) throw new Error('No object files for iOS SDK part ' + name)
    return { ...part, inputs }
  })
}

export async function oneIosSdkBindings(
  toolchain: SwiftToolchain,
  slots: number,
  frameworks: string[],
  selection?: SdkLinkSelection,
): Promise<Map<string, string[]>> {
  const sdk = await oneSdkInputs(frameworks.toSorted(), selection)
  if (!sdk) return new Map()
  const sources = [...sdk.files].flatMap(([name, path]) =>
    shardOneSDKBindingSource(name, readFileSync(path, 'utf8')),
  )
  return compileIosSdkBindings(toolchain, slots, sdk, sources)
}

async function compileIosSdkBindings(
  toolchain: SwiftToolchain,
  slots: number,
  sdk: NonNullable<Awaited<ReturnType<typeof oneSdkInputs>>>,
  sources: ReturnType<typeof shardOneSDKBindingSource>,
) {
  const runtime = join(oneNativeSources.apple, 'ios/SDK/OneSDKRuntime.swift')
  const swiftFlags = swiftCompilerFlags(toolchain, '-Osize')
  const portableSwiftFlags = swiftFlags.map((flag) =>
    flag === toolchain.sdkPath ? '<sdk>' : flag,
  )
  const sdkSettings = readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8')
  const swiftVersion = execFileSync(
    'xcrun',
    ['--sdk', toolchain.sdk, 'swiftc', '--version'],
    { encoding: 'utf8', windowsHide: true },
  )
  const hash = createHash('sha256').update(
    JSON.stringify([
      portableSwiftFlags,
      swiftVersion.split('\n')[0] ?? swiftVersion,
      sdkSettings,
      sdk.generation,
      sdk.swiftFlags,
    ]),
  )
  for (const file of [
    runtime,
    import.meta.path,
    join(import.meta.dirname, 'swift-module.ts'),
    join(import.meta.dirname, 'one-sdk.ts'),
    join(import.meta.dirname, '../../../one-v3/native/apple/sdk-generator/c-linkage.ts'),
  ])
    hash.update(readFileSync(file)).update('\0')
  for (const { name, source } of sources)
    hash.update(name).update('\0').update(source).update('\0')

  const moduleName = 'one-sdk-bindings-' + toolchain.sdk
  const key = hash.digest('hex').slice(0, 16)
  const { directory, objects } = await storedModule(
    moduleName,
    key,
    ['objects'],
    async (directory) => {
      const expectedObjects = sources.map(({ name }) => join(directory, name + '.o'))
      const fleet = iosFleetObjects(directory, moduleName, key)
      if (
        (await fleet?.restore()) &&
        existsSync(join(directory, 'OneSDKBindings.swiftmodule')) &&
        expectedObjects.every((file) => existsSync(file))
      ) {
        return { objects: expectedObjects }
      }
      const runtimeModule = join(directory, 'runtime')
      // the alias exposes only the SDK runtime API during compilation.
      // the full controls module already provides those symbols at link time.
      // c++ interop collapses distinct objc option sets with the same swift name.
      await swiftModule(toolchain, runtimeModule, 'PeachOneControls', [runtime], [], [])
      const sourceDir = join(directory, 'sources')
      mkdirSync(sourceDir, { recursive: true })
      const outputMap: Record<string, { object: string }> = {}
      const sdkConditions = swiftSDKConditions(sdkSettings)
      const conditions = new Set<string>()
      for (const { name, source } of sources) {
        const path = join(sourceDir, name)
        writeFileSync(path, source)
        outputMap[path] = { object: join(directory, name + '.o') }
        for (const condition of sdkConditions(source)) conditions.add(condition)
      }
      const outputFileMap = join(directory, 'output-file-map.json')
      writeFileSync(outputFileMap, JSON.stringify(outputMap))
      // each batch keeps a separate copy of the SDK and the other Swift files.
      const jobs = Math.min(slots, 4)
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
        '-emit-module-path',
        join(directory, 'OneSDKBindings.swiftmodule'),
        '-output-file-map',
        outputFileMap,
        '-emit-object',
        '-I',
        runtimeModule,
        '-module-alias',
        'One=PeachOneControls',
        ...sdk.support(join(directory, 'sdk-support'), toolchain.sdkPath),
        ...sdk.swiftFlags,
        ...[...conditions].sort().flatMap((condition) => ['-D', condition]),
        ...Object.keys(outputMap),
      ])
      await fleet?.publish()
      return { objects: Object.values(outputMap).map(({ object }) => object) }
    },
  )
  const inputs = new Map<string, string[]>()
  for (const [index, object] of objects.entries()) {
    const name = sources[index]!.originalName.slice('OneSDK_'.length, -'.swift'.length)
    const group = inputs.get(name)
    if (group) group.push(object)
    else inputs.set(name, [object])
  }
  return inputs
}
