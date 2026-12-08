import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import { totalmem } from 'node:os'
import { basename, dirname, join } from 'node:path'
import {
  swiftCompilerFlags,
  swiftSDKConditions,
  type SwiftToolchain,
} from './swift-module'

export const swiftModuleSuffixes = [
  '.swiftmodule',
  '.swiftdoc',
  '.swiftsourceinfo',
  '.abi.json',
  '-Swift.h',
]

export async function incrementalSwiftObjects(
  toolchain: SwiftToolchain,
  state: string,
  name: string,
  sources: { source: string; file: string }[],
  flags: string[],
  optimization: '-O' | '-Osize',
  slots: number,
) {
  const sdkConditions = swiftSDKConditions(
    readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8'),
  )
  const conditions = new Set<string>()
  const outputMap: Record<string, { object?: string; 'swift-dependencies': string }> = {
    '': { 'swift-dependencies': join(state, name + '.priors') },
  }
  const files = sources.map(({ source, file }) => {
    const input = join(state, 'sources', file)
    const output = join(state, 'objects', file)
    const bytes = readFileSync(source)
    for (const condition of sdkConditions(bytes.toString('utf8')))
      conditions.add(condition)
    if (!existsSync(input) || !readFileSync(input).equals(bytes)) {
      mkdirSync(dirname(input), { recursive: true })
      writeFileSync(input, bytes)
    }
    mkdirSync(dirname(output), { recursive: true })
    const object = output + '.o'
    outputMap[input] = { object, 'swift-dependencies': output + '.swiftdeps' }
    return {
      source,
      input,
      object,
      previous: statSync(object, { throwIfNoEntry: false })?.mtimeMs,
    }
  })
  const map = join(state, 'output-file-map.json')
  writeFileSync(map, JSON.stringify(outputMap))
  const prefix = join(state, name)
  await toolchain.run('xcrun', [
    ...swiftCompilerFlags(toolchain, optimization),
    '-incremental',
    '-enable-batch-mode',
    '-j',
    String(Math.min(slots, totalmem() >= 48 * 1024 ** 3 ? 8 : 4)),
    '-module-name',
    name,
    '-module-cache-path',
    join(state, 'module-cache'),
    '-emit-module-path',
    prefix + '.swiftmodule',
    '-emit-objc-header-path',
    prefix + '-Swift.h',
    '-emit-object',
    '-output-file-map',
    map,
    ...flags,
    ...[...conditions].sort().flatMap((condition) => ['-D', condition]),
    ...files.map(({ input }) => input),
  ])
  const rebuilt = files.filter(
    ({ object, previous }) => statSync(object).mtimeMs !== previous,
  ).length
  return { prefix, files, rebuilt }
}

export async function linkSwiftObjects(
  toolchain: SwiftToolchain,
  output: string,
  objects: string[],
) {
  const minimum = toolchain.target.match(/apple-ios([\d.]+)/)?.[1]
  const sdkVersion: unknown = JSON.parse(
    readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8'),
  ).Version
  if (!minimum || typeof sdkVersion !== 'string')
    throw new Error('missing Swift linker deployment target or SDK version')
  const platform = toolchain.sdk === 'iphoneos' ? 'ios' : 'ios-simulator'
  const list = output + '.inputs.txt'
  writeFileSync(list, objects.join('\n') + '\n')
  await toolchain.run('xcrun', [
    '--sdk',
    toolchain.sdk,
    'ld',
    '-r',
    '-arch',
    'arm64',
    '-platform_version',
    platform,
    minimum,
    sdkVersion,
    // the objective-c host resolves swift class symbols in the final link.
    '-keep_private_externs',
    '-filelist',
    list,
    '-o',
    output,
  ])
}

export async function incrementalSwiftModule(
  toolchain: SwiftToolchain,
  directory: string,
  name: string,
  sources: string[],
  flags: string[],
  headers: string[],
  jobs: number,
) {
  const state = join(directory, 'swift-incremental', name)
  const interopHash = createHash('sha256').update(
    JSON.stringify([
      swiftCompilerFlags(toolchain, '-O'),
      readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8'),
      flags,
    ]),
  )
  for (const header of headers)
    interopHash.update(header).update('\0').update(readFileSync(header))
  const interop = interopHash.digest('hex')
  const inputHash = createHash('sha256').update(interop)
  const inputs = [...new Set(sources)].map((source) => {
    inputHash.update(source).update('\0').update(readFileSync(source))
    return {
      source,
      file: join(createHash('sha256').update(source).digest('hex'), basename(source)),
    }
  })
  const identity = inputHash.digest('hex')
  const output = join(directory, name)
  const object = output + '.o'
  const receipt = object + '.inputs'
  if (
    existsSync(object) &&
    existsSync(receipt) &&
    readFileSync(receipt, 'utf8') === identity
  )
    return object

  const interopReceipt = join(state, 'interop.inputs')
  if (!existsSync(interopReceipt) || readFileSync(interopReceipt, 'utf8') !== interop) {
    rmSync(state, { recursive: true, force: true })
    mkdirSync(state, { recursive: true })
    writeFileSync(interopReceipt, interop)
  }
  const started = performance.now()
  const { prefix, files, rebuilt } = await incrementalSwiftObjects(
    toolchain,
    state,
    name,
    inputs,
    flags,
    '-O',
    jobs,
  )
  console.log(
    `iOS ${toolchain.sdk}: compile ${name} (${rebuilt}/${files.length} files) in ${((performance.now() - started) / 1000).toFixed(2)}s`,
  )
  await linkSwiftObjects(
    toolchain,
    prefix + '.o',
    files.map(({ object }) => object),
  )
  rmSync(receipt, { force: true })
  for (const suffix of ['.o', ...swiftModuleSuffixes])
    copyFileSync(prefix + suffix, output + suffix)
  writeFileSync(receipt, identity)
  return object
}
