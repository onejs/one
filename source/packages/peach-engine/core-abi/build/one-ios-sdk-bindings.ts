import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { transform } from 'esbuild'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { readSdkFacade } from '../../../one-v3/native/apple/sdk-generator/app'
import { sdkGeneratorRevision } from '../../../one-v3/native/apple/sdk-generator/cache'
import { generateAppSdkLinkParts } from '../../../one-v3/native/apple/sdk-generator/link-parts'
import { shardOneSDKBindingSource } from '../../../peach-globals/build/one-sdk-shard'
import { packSDKSource } from '../apple/runtime'
import { iosFleetObjects } from './ios-fleet-objects'
import { oneSdkInputs, sdkGeneratorDirectory, typedSdkFrameworks } from './one-sdk'
import { compileSdkSources } from './sdk-bindings-compile'
import { storedModule } from './store'
import { swiftCompilerFlags, type SwiftToolchain } from './swift-module'
import type { SdkLinkSelection } from '../../../one-v3/native/apple/sdk-generator/app'
import type { AppleSdkPlatform } from '../../../one-v3/native/apple/sdk-generator/target'
import type { RuntimeSDKSelectionPart, RuntimeSDKSource } from '../apple/runtime'

const sdkRuntime = join(oneNativeSources.apple, 'ios/SDK/OneSDKRuntime.swift')

// what a runtime slice carries: objects for the precompiled frameworks, and Swift an
// installed build compiles for the rest of the frameworks One declares
export async function oneRuntimeSdkBindings(
  toolchain: SwiftToolchain,
  slots: number,
  precompiled: string[],
  output: string,
  platform: AppleSdkPlatform = 'ios',
) {
  const available = new Set(precompiled)
  const parts = await generateAppSdkLinkParts({
    frameworks: [...new Set([...precompiled, ...typedSdkFrameworks(platform)])],
    precompiled: available,
    platform,
    jobs: slots,
  })
  const sdk = await oneSdkInputs(precompiled, undefined, platform)
  if (!sdk) throw new Error('A One runtime needs its precompiled SDK frameworks')
  const compiled = new Set<string>()
  const types = new Set(precompiled)
  for (const part of parts) {
    if (
      !('table' in part) ||
      !available.has(part.framework) ||
      part.requires.some((name) => !available.has(name))
    )
      continue
    compiled.add(part.name)
    for (const name of part.types) types.add(name)
  }
  for (const part of parts)
    if (!('table' in part) && types.has(part.framework)) compiled.add(part.name)
  const objects = await compileSdkBindings(
    toolchain,
    slots,
    sdk,
    precompiled,
    parts.flatMap(({ name, source }) =>
      source === undefined || !compiled.has(name)
        ? []
        : shardOneSDKBindingSource(name, source),
    ),
  )
  const sdkSelection: RuntimeSDKSelectionPart[] = []
  const sources = new Map<string, RuntimeSDKSource[]>()
  for (const { name, source, ...part } of parts) {
    const inputs = compiled.has(name)
      ? objects.get(name.slice('OneSDK_'.length, -'.swift'.length))
      : []
    if (!inputs) throw new Error('No object files for Apple SDK part ' + name)
    if (inputs.length || available.has(part.framework))
      sdkSelection.push(
        'protocol' in part
          ? { ...part, types: part.types.filter((name) => types.has(name)), inputs }
          : { ...part, inputs },
      )
    // a source part typechecks against the conformances its values use, compiled or not
    if (source === undefined || (inputs.length && !('typesOnly' in part))) continue
    const group = sources.get(part.framework)
    const saved = { ...part, name, source, inputs: [] }
    if (group) group.push(saved)
    else sources.set(part.framework, [saved])
  }
  const directory = join(output, 'sdk-sources')
  mkdirSync(directory, { recursive: true })
  const revision = sdkGeneratorRevision()
  const save = (name: string, value: unknown) => {
    const file = join(directory, name + '.zst')
    writeFileSync(file, packSDKSource(value))
    return file
  }
  return {
    sdkSelection,
    sdkSources: new Map(
      Array.from(sources, ([name, parts]) => [
        name,
        save('OneSDK_' + name, { generator: sdkGeneratorDirectory, revision, parts }),
      ]),
    ),
    sdkRuntimeSource: save('OneSDKRuntime', readFileSync(sdkRuntime, 'utf8')),
  }
}

// the Mac facade of every framework One declares, without the types and comments only an
// editor reads
export async function macRuntimeFacades(output: string) {
  const directory = join(output, 'sdk-facades')
  mkdirSync(directory, { recursive: true })
  const facades = new Map<string, string>()
  for (const name of typedSdkFrameworks('macos')) {
    const file = join(directory, name + '.ts')
    const { code } = await transform(await readSdkFacade(name, 'macos'), {
      loader: 'ts',
      minifyWhitespace: true,
      target: 'esnext',
    })
    writeFileSync(file, code)
    facades.set(name + '.ts', file)
  }
  return facades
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
  return compileSdkBindings(toolchain, slots, sdk, frameworks, sources)
}

async function compileSdkBindings(
  toolchain: SwiftToolchain,
  slots: number,
  sdk: NonNullable<Awaited<ReturnType<typeof oneSdkInputs>>>,
  frameworks: readonly string[],
  sources: ReturnType<typeof shardOneSDKBindingSource>,
) {
  const swiftFlags = swiftCompilerFlags(toolchain, '-Osize')
  const portableSwiftFlags = swiftFlags.map((flag) =>
    flag === toolchain.sdkPath ? '<sdk>' : flag,
  )
  const sdkSettings = readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8')
  const swiftVersion = execFileSync(
    'xcrun',
    ['--sdk', toolchain.sdk, 'swiftc', '--version'],
    { encoding: 'utf8' },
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
    sdkRuntime,
    import.meta.path,
    join(import.meta.dirname, 'sdk-bindings-compile.ts'),
    join(import.meta.dirname, 'swift-module.ts'),
    join(import.meta.dirname, 'one-sdk.ts'),
    join(import.meta.dirname, '../../../one-v3/native/apple/sdk-generator/c-linkage.ts'),
  ])
    hash.update(readFileSync(file)).update('\0')
  for (const { name, source } of sources)
    hash.update(name).update('\0').update(source).update('\0')

  const moduleName = 'one-sdk-bindings-' + toolchain.sdk
  const key = hash.digest('hex').slice(0, 16)
  const { objects } = await storedModule(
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
      await compileSdkSources({
        toolchain,
        directory,
        runtime: sdkRuntime,
        sources,
        frameworks,
        // each batch keeps a separate copy of the SDK and the other Swift files.
        jobs: Math.min(slots, 4),
        flags: ['-emit-module-path', join(directory, 'OneSDKBindings.swiftmodule')],
      })
      await fleet?.publish()
      return { objects: expectedObjects }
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
