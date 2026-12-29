import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, renameSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { compileSdkSources } from '../build/sdk-bindings-compile'
import { createObjectCompiler, nativeBuildJobs } from '../closure/objectCompiler'
import type { SdkLinkSelection } from '../../../one-v3/native/apple/sdk-generator/app'
import type { SwiftToolchain } from '../build/swift-module'
import type { readAppleRuntime } from './runtime'

export async function linkInstalledSdkSelection({
  runtime,
  frameworks,
  selection,
  output,
  toolchain,
}: {
  runtime: ReturnType<typeof readAppleRuntime>
  frameworks: readonly string[]
  selection?: SdkLinkSelection
  output: string
  toolchain: SwiftToolchain
}) {
  if (!frameworks.length) return { inputs: [], generated: [] }
  const macos = runtime.sdk === 'macosx'
  const wholeTables = new Set(frameworks.filter((name) => !selection?.entries.has(name)))
  const inputs: string[] = []
  const cases = new Map<string, string[]>(frameworks.map((name) => [name, []]))
  const loaded = new Map<string, ReturnType<typeof runtime.sdkSourceParts>>()
  const sourceParts = (framework: string) => {
    let parts = loaded.get(framework)
    if (!parts) loaded.set(framework, (parts = runtime.sdkSourceParts(framework)))
    return parts
  }
  const precompiled = new Set(runtime.sdkFrameworks)
  const compiled = new Map<string, ReturnType<typeof sourceParts>[number]>()
  const types = new Set<string>(frameworks)
  for (const framework of frameworks) {
    const used = selection?.entries.get(framework)
    const entries = cases.get(framework)
    for (const part of precompiled.has(framework)
      ? runtime.sdkSelection
      : sourceParts(framework)) {
      if (part.framework !== framework || !('table' in part)) continue
      const ids = used ? part.ids.filter((id) => used.has(id)) : part.ids
      if (!ids.length) continue
      const missing = part.requires.filter((name) => !cases.has(name))
      const action = missing.length
        ? `*imports = @${JSON.stringify('import ' + missing.map((name) => (macos ? 'one/macos/' : 'one/ios/') + name).join(' and '))}; return nil;`
        : `return @${JSON.stringify(part.table)};`
      entries?.push('    ' + ids.map((id) => `case ${id}:`).join(' ') + ' ' + action)
      if (missing.length) continue
      for (const name of part.types) types.add(name)
      if (part.inputs.length) inputs.push(...part.inputs)
      else {
        const source = sourceParts(framework).find(
          (candidate) => 'table' in candidate && candidate.table === part.table,
        )
        if (!source) throw new Error('This One runtime is missing ' + part.table)
        compiled.set(source.name, source)
      }
    }
  }
  const linksProtocol = (part: { framework: string; protocol: string }) =>
    selection
      ? selection.protocols.has(part.protocol) || wholeTables.has(part.framework)
      : types.has(part.framework)
  // a framework's conformances and factories come from its objects when it has them
  const withObjects = new Set(
    runtime.sdkSelection.flatMap((part) => ('typesOnly' in part ? part.framework : [])),
  )
  for (const part of runtime.sdkSelection)
    if ('protocol' in part && linksProtocol(part)) {
      inputs.push(...part.inputs)
      for (const name of part.types) types.add(name)
    }
  // a set visits the modules a factory adds while this loop runs
  for (const framework of types) {
    if (withObjects.has(framework)) continue
    for (const part of sourceParts(framework))
      if ('protocol' in part && linksProtocol(part)) {
        compiled.set(part.name, part)
        for (const name of part.types) types.add(name)
      }
  }
  for (const part of runtime.sdkSelection)
    if ('typesOnly' in part && types.has(part.framework)) inputs.push(...part.inputs)

  const directory = join(output, 'sdk-link-selection')
  mkdirSync(directory, { recursive: true })
  const objects = compiled.size
    ? await compileSources(
        [
          ...compiled.values(),
          ...[...types].flatMap((name) =>
            sourceParts(name).filter((part) => 'typesOnly' in part),
          ),
        ],
        withObjects,
      )
    : []
  const source = join(directory, 'OneInstalledSDK.m')
  writeFileSync(
    source,
    [
      `#import <Foundation/Foundation.h>
@protocol OneInstalledSDKSelection <NSObject>
- (NSString *)framework;
- (NSString *)destinationForEntry:(int64_t)entry requiredImports:(NSString **)imports;
@end`,
      ...[...cases].map(([name, cases]) => {
        const type = `OneSDKTable_${name}_${macos ? 'macos_' : ''}${runtime.sdkGeneration}`
        return `
@interface ${type} : NSObject <OneInstalledSDKSelection>
@end
@implementation ${type}
- (NSString *)framework { return @"${name}"; }
- (NSString *)destinationForEntry:(int64_t)entry requiredImports:(NSString **)imports {
  switch (entry) {
${cases.join('\n')}
    default: return nil;
  }
}
@end`
      }),
      '',
    ].join('\n'),
  )
  const compiler = execFileSync('xcrun', ['--sdk', toolchain.sdk, '-f', 'clang'], {
    encoding: 'utf8',
  }).trim()
  const compile = createObjectCompiler({
    output: directory,
    repo: directory,
    mode: toolchain.sdk,
    compiler,
    version: execFileSync(compiler, ['--version'], { encoding: 'utf8' }),
    run: toolchain.run,
  })
  const object = join(directory, 'OneInstalledSDK.o')
  await compile(
    source,
    object,
    ['-target', toolchain.target, '-isysroot', toolchain.sdkPath, '-fobjc-arc', '-Os'],
    [],
  )
  return { inputs, generated: [object, ...objects] }

  // the swift for entries this runtime has no objects for, kept until they, the runtime
  // or xcode change
  async function compileSources(
    parts: ReturnType<typeof sourceParts>,
    linked: ReadonlySet<string>,
  ) {
    const runtimeSource = runtime.sdkRuntimeSource()
    const swift = { ...toolchain, debugLines: false }
    const key = createHash('sha256')
      .update(
        JSON.stringify([
          runtime.consumerToolchain,
          toolchain.target,
          toolchain.optimizeSwift,
          frameworks,
          runtimeSource,
          parts.map(({ name, source }) => [name, source]),
        ]),
      )
      .digest('hex')
      .slice(0, 16)
    const sources = join(directory, 'sources')
    const objects = join(sources, key)
    if (!existsSync(objects)) {
      console.error('Compiling SDK bindings for ' + frameworks.join(', '))
      const staging = objects + '.' + process.pid
      rmSync(sources, { recursive: true, force: true })
      mkdirSync(staging, { recursive: true })
      const file = join(staging, 'OneSDKRuntime.swift')
      writeFileSync(file, runtimeSource)
      await compileSdkSources({
        toolchain: swift,
        directory: staging,
        runtime: file,
        sources: parts,
        frameworks,
        jobs: Math.min(nativeBuildJobs(), 4),
        // the tables call deprecated API on purpose
        flags: ['-suppress-warnings'],
      })
      rmSync(join(staging, 'swift-module-cache'), { recursive: true, force: true })
      renameSync(staging, objects)
    }
    // conformances the runtime already has objects for compile only to check the rest
    return parts
      .filter((part) => !('typesOnly' in part && linked.has(part.framework)))
      .map(({ name }) => join(objects, name + '.o'))
  }
}
