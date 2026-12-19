import { execFileSync } from 'node:child_process'
import { mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { createObjectCompiler } from '../closure/objectCompiler'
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
  const wholeTables = new Set(frameworks.filter((name) => !selection?.entries.has(name)))
  const types = new Set<string>(frameworks)
  const inputs: string[] = []
  const cases = new Map<string, string[]>(frameworks.map((name) => [name, []]))
  for (const part of runtime.sdkSelection) {
    const entries = cases.get(part.framework)
    if (!entries || !('table' in part)) continue
    const used = selection?.entries.get(part.framework)
    const ids = used ? part.ids.filter((id) => used.has(id)) : part.ids
    if (!ids.length) continue
    const missing = part.requires.filter((name) => !cases.has(name))
    const action = missing.length
      ? `*imports = @${JSON.stringify('import ' + missing.map((name) => 'one/ios/' + name).join(' and '))}; return nil;`
      : `return @${JSON.stringify(part.table)};`
    entries.push('    ' + ids.map((id) => `case ${id}:`).join(' ') + ' ' + action)
    if (!missing.length) {
      inputs.push(...part.inputs)
      for (const name of part.types) types.add(name)
    }
  }
  for (const part of runtime.sdkSelection) {
    if ('typesOnly' in part && types.has(part.framework)) inputs.push(...part.inputs)
    if (
      'protocol' in part &&
      (selection
        ? selection.protocols.has(part.protocol) || wholeTables.has(part.framework)
        : types.has(part.framework))
    )
      inputs.push(...part.inputs)
  }

  const directory = join(output, 'sdk-link-selection')
  mkdirSync(directory, { recursive: true })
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
        const type = 'OneSDKTable_' + name + '_' + runtime.sdkGeneration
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
    windowsHide: true,
  }).trim()
  const compile = createObjectCompiler({
    output: directory,
    repo: directory,
    mode: toolchain.sdk,
    compiler,
    version: execFileSync(compiler, ['--version'], {
      encoding: 'utf8',
      windowsHide: true,
    }),
    run: toolchain.run,
  })
  const object = join(directory, 'OneInstalledSDK.o')
  await compile(
    source,
    object,
    ['-target', toolchain.target, '-isysroot', toolchain.sdkPath, '-fobjc-arc', '-Os'],
    [],
  )
  return { inputs, generated: [object] }
}
