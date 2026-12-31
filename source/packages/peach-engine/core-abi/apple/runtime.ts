import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs'
import {
  basename,
  dirname,
  extname,
  isAbsolute,
  join,
  relative,
  resolve,
} from 'node:path'
import {
  jsonArray,
  jsonCount,
  jsonObject,
  jsonOneOf,
  jsonOptional,
  jsonPattern,
  jsonRecord,
  jsonString,
} from '@one/native-engine/json'
import { generation } from '../../../one-v3/native/apple/sdk-generation.json'
import { sha256 } from '../build/file-hash'
import {
  indexedRuntimeFiles,
  isRuntimeFile,
  isSha256,
  verifyRuntimeFiles,
  writeRuntime,
  type RuntimeFile,
} from '../build/runtime-files'
import { appleTarget, type AppleSDK } from './link'

const orderFileFlag = '-Wl,-order_file,'
const relocatableArguments = new Set([
  '-Wl,-rpath,@executable_path/Frameworks',
  '-Wl,-rpath,@executable_path/../Frameworks',
])
const runtimeFormat = 6
const isXcodeVersion = jsonPattern(/^\d+(?:\.\d+)+$/)
const isRuntimeSDK = jsonOneOf(['iphoneos', 'iphonesimulator', 'macosx'])
const isFrameworkName = jsonPattern(/^[A-Za-z_]\w*$/)
type FileReference = { file: number; prefix?: typeof orderFileFlag }
type LinkInput = string | FileReference
type SDKSelectionPart<T> = { framework: string; inputs: T[] } & (
  | { table: string; ids: number[]; requires: string[]; types: string[] }
  | { protocol: string; types: string[] }
  | { typesOnly: true }
)
type AppleToolchain = { xcode: string; sdk: string; clang: string; swift: string }
type CompileKit = {
  files: { path: string; sha256: string }[]
  swiftFlags: string[]
  nativeFlags: string[]
  headers: string[]
}
type AppleRuntimeManifest = {
  format: typeof runtimeFormat
  sdk: AppleSDK
  arch: 'arm64'
  abi: string
  deploymentTarget: string
  sdkGeneration: string
  appleToolchain: AppleToolchain
  compilerRevision: string
  engineObject: FileReference
  hostScript: FileReference
  imageTool?: FileReference
  files: RuntimeFile[]
  inputs: LinkInput[]
  services: string[]
  sdkFrameworks: string[]
  sdkFacades?: Record<string, FileReference>
  sdkSelection: SDKSelectionPart<FileReference>[]
  // the parts an installed build compiles, zstd JSON by framework
  sdkSources: Record<string, FileReference>
  sdkRuntimeSource: FileReference
  serviceInputs: Record<string, LinkInput[]>
  groupInputs: AppleRuntimeGroupInputs<LinkInput>[]
  features: string[]
  // the react-native version a react native runtime's native sources came from
  reactNativeVersion?: string
  compileKit?: CompileKit
  swiftPackageLibrary?: FileReference
}
export type AppleRuntimeGroupInputs<T = string> = {
  requires: string[]
  excludes?: string[]
  framework?: string
  inputs: T[]
  otherwise: T[]
}
const isInteger = (value: unknown): value is number => Number.isInteger(value)
const isStrings = (value: unknown): value is string[] => jsonArray(value, jsonString)
function isFileReference(value: unknown): value is FileReference {
  return (
    jsonObject(value) &&
    jsonCount(value.file) &&
    (value.prefix === undefined || value.prefix === orderFileFlag)
  )
}
const isLinkInput = (value: unknown): value is LinkInput =>
  jsonString(value) || isFileReference(value)
function isGroupInputs<T>(isInput: (value: unknown) => value is T) {
  return (value: unknown): value is AppleRuntimeGroupInputs<T> =>
    jsonObject(value) &&
    isStrings(value.requires) &&
    jsonOptional(value.excludes, isStrings) &&
    jsonOptional(value.framework, isFrameworkName) &&
    jsonArray(value.inputs, isInput) &&
    jsonArray(value.otherwise, isInput)
}
export function isAppleRuntimeGroupInputs(
  value: unknown,
): value is AppleRuntimeGroupInputs[] {
  return jsonArray(value, isGroupInputs(jsonString))
}
function isSDKSelectionPart<T>(isInput: (value: unknown) => value is T) {
  return (value: unknown): value is SDKSelectionPart<T> =>
    jsonObject(value) &&
    jsonString(value.framework) &&
    jsonArray(value.inputs, isInput) &&
    ((jsonString(value.table) &&
      jsonArray(value.ids, isInteger) &&
      isStrings(value.requires) &&
      isStrings(value.types)) ||
      (jsonString(value.protocol) && isStrings(value.types)) ||
      value.typesOnly === true)
}
// app-owned Swift and Nitro sources compile against these interfaces, never One's sources
const kitToken = '{kit}'
const kitExtensions = new Set([
  '.h',
  '.hpp',
  '.modulemap',
  '.swiftmodule',
  '.swiftinterface',
])
function isCompileKit(value: unknown): value is CompileKit {
  return (
    jsonObject(value) &&
    jsonArray(
      value.files,
      (file): file is CompileKit['files'][number] =>
        jsonObject(file) && jsonString(file.path) && isSha256(file.sha256),
    ) &&
    isStrings(value.swiftFlags) &&
    isStrings(value.nativeFlags) &&
    isStrings(value.headers)
  )
}
function isAppleToolchain(value: unknown): value is AppleToolchain {
  return (
    jsonObject(value) &&
    isXcodeVersion(value.xcode) &&
    jsonString(value.sdk) &&
    jsonString(value.clang) &&
    jsonString(value.swift)
  )
}
function isManifest(value: unknown): value is AppleRuntimeManifest {
  return (
    jsonObject(value) &&
    value.format === runtimeFormat &&
    isRuntimeSDK(value.sdk) &&
    value.arch === 'arm64' &&
    jsonString(value.abi) &&
    jsonString(value.deploymentTarget) &&
    jsonString(value.sdkGeneration) &&
    isAppleToolchain(value.appleToolchain) &&
    jsonString(value.compilerRevision) &&
    isFileReference(value.engineObject) &&
    isFileReference(value.hostScript) &&
    jsonOptional(value.imageTool, isFileReference) &&
    jsonArray(value.files, isRuntimeFile) &&
    jsonArray(value.inputs, isLinkInput) &&
    isStrings(value.services) &&
    isStrings(value.sdkFrameworks) &&
    (value.sdkFacades === undefined || jsonRecord(value.sdkFacades, isFileReference)) &&
    jsonArray(value.sdkSelection, isSDKSelectionPart(isFileReference)) &&
    jsonRecord(value.sdkSources, isFileReference) &&
    isFileReference(value.sdkRuntimeSource) &&
    jsonRecord(value.serviceInputs, (inputs): inputs is LinkInput[] =>
      jsonArray(inputs, isLinkInput),
    ) &&
    jsonArray(value.groupInputs, isGroupInputs(isLinkInput)) &&
    isStrings(value.features) &&
    jsonOptional(value.reactNativeVersion, jsonString) &&
    jsonOptional(value.compileKit, isCompileKit) &&
    jsonOptional(value.swiftPackageLibrary, isFileReference)
  )
}

export type RuntimeSDKSelectionPart = SDKSelectionPart<string>
export type RuntimeSDKSource = SDKSelectionPart<string> & { name: string; source: string }
const isRuntimeSDKPart = isSDKSelectionPart(jsonString)
const isRuntimeSDKSource = (value: unknown): value is RuntimeSDKSource =>
  jsonObject(value) &&
  jsonString(value.name) &&
  jsonString(value.source) &&
  isRuntimeSDKPart(value)

// generated Swift ships compressed, with the generator that wrote it so a release can
// trace it to One's public source
type RuntimeSDKSourceFile = {
  generator: string
  revision: string
  parts: RuntimeSDKSource[]
}
export function readSDKSourceFile(path: string): RuntimeSDKSourceFile {
  const file = unpackSDKSource(path)
  if (
    !jsonObject(file) ||
    !jsonString(file.generator) ||
    !isSha256(file.revision) ||
    !jsonArray(file.parts, isRuntimeSDKSource)
  )
    throw new Error('Invalid One runtime SDK source: ' + basename(path))
  return { generator: file.generator, revision: file.revision, parts: file.parts }
}
export function readSDKRuntimeSource(path: string) {
  const source = unpackSDKSource(path)
  if (!jsonString(source)) throw new Error('Invalid One SDK runtime source')
  return source
}

export const packSDKSource = (value: unknown) =>
  Bun.zstdCompressSync(JSON.stringify(value), { level: 19 })
const unpackSDKSource = (path: string): unknown =>
  JSON.parse(new TextDecoder().decode(Bun.zstdDecompressSync(readFileSync(path))))

type RuntimeFiles = {
  compiler: string
  engineObject: string
  hostScript: string
  imageTool?: string
  inputs: readonly string[]
  sdkFacades?: ReadonlyMap<string, string>
  sdkSelection: RuntimeSDKSelectionPart[]
  sdkSources: ReadonlyMap<string, string>
  sdkRuntimeSource: string
  serviceInputs?: Readonly<Record<string, readonly string[]>>
  groupInputs?: readonly AppleRuntimeGroupInputs[]
  compileKit?: AppleCompileKit
  reactNativeVersion?: string
  // the Mac package host each app Swift package dylib links, its module in the kit
  swiftPackageLibrary?: string
}
export type AppleCompileKit = {
  directory: string
  swiftFlags: readonly string[]
  nativeFlags: readonly string[]
  headers: readonly string[]
}

export function appleSDKPath(sdk: AppleSDK) {
  return xcrun(sdk, ['--show-sdk-path'])
}

function xcrun(sdk: AppleSDK, args: string[]) {
  // runner-toolchain-platform: darwin
  return execFileSync('xcrun', ['--sdk', sdk, ...args], {
    encoding: 'utf8',
  }).trim()
}

function xcodeVersion() {
  const xcode = /^Xcode (\S+)/.exec(
    // runner-toolchain-platform: darwin
    execFileSync('xcodebuild', ['-version'], { encoding: 'utf8' }),
  )?.[1]
  if (!isXcodeVersion(xcode)) throw new Error('Unrecognized Xcode version: ' + xcode)
  return xcode
}

function swiftVersion(sdk: AppleSDK) {
  return xcrun(sdk, ['swiftc', '--version']).split('\n')[0]
}

export function appleToolchain(sdk: AppleSDK, xcode = xcodeVersion()) {
  return {
    xcode,
    sdk: xcrun(sdk, ['--show-sdk-build-version']),
    clang: xcrun(sdk, ['clang++', '--version']).split('\n')[0],
    swift: swiftVersion(sdk),
  }
}

export function writeAppleRuntime(
  destination: string,
  runtime: RuntimeFiles &
    Pick<
      AppleRuntimeManifest,
      'sdk' | 'abi' | 'deploymentTarget' | 'services' | 'sdkFrameworks' | 'features'
    >,
) {
  return writeRuntime(destination, (staging) => {
    const { files, saveFile } = indexedRuntimeFiles(staging)
    function input(arg: string): LinkInput {
      if (isAbsolute(arg)) return saveFile(arg)
      if (arg.startsWith(orderFileFlag))
        return {
          ...saveFile(arg.slice(orderFileFlag.length)),
          prefix: orderFileFlag,
        }
      if (arg.includes('/') && !relocatableArguments.has(arg))
        throw new Error('Unrelocatable Apple runtime link argument: ' + arg)
      return arg
    }
    const manifest: AppleRuntimeManifest = {
      format: runtimeFormat,
      arch: 'arm64',
      sdk: runtime.sdk,
      abi: runtime.abi,
      deploymentTarget: runtime.deploymentTarget,
      sdkGeneration: generation,
      appleToolchain: appleToolchain(runtime.sdk),
      compilerRevision: execFileSync(runtime.compiler, ['--revision'], {
        encoding: 'utf8',
      }).trim(),
      engineObject: saveFile(runtime.engineObject),
      hostScript: saveFile(runtime.hostScript),
      imageTool: runtime.imageTool ? saveFile(runtime.imageTool) : undefined,
      services: runtime.services,
      sdkFrameworks: runtime.sdkFrameworks,
      sdkFacades:
        runtime.sdkFacades &&
        Object.fromEntries(
          Array.from(runtime.sdkFacades, ([name, file]) => [name, saveFile(file)]),
        ),
      sdkSelection: runtime.sdkSelection.map(({ inputs, ...part }) => ({
        ...part,
        inputs: inputs.map((path) => saveFile(path)),
      })),
      sdkSources: Object.fromEntries(
        Array.from(runtime.sdkSources, ([name, file]) => [name, saveFile(file)]),
      ),
      sdkRuntimeSource: saveFile(runtime.sdkRuntimeSource),
      serviceInputs: Object.fromEntries(
        Object.entries(runtime.serviceInputs ?? {}).map(([name, files]) => [
          name,
          files.map(input),
        ]),
      ),
      groupInputs: (runtime.groupInputs ?? []).map(({ inputs, otherwise, ...part }) => ({
        ...part,
        inputs: inputs.map(input),
        otherwise: otherwise.map(input),
      })),
      features: runtime.features,
      reactNativeVersion: runtime.reactNativeVersion,
      inputs: runtime.inputs.map(input),
      files,
      compileKit:
        runtime.compileKit && writeCompileKit(runtime.compileKit, join(staging, 'kit')),
      swiftPackageLibrary: runtime.swiftPackageLibrary
        ? saveFile(runtime.swiftPackageLibrary)
        : undefined,
    }
    return manifest
  })
}

function writeCompileKit(kit: AppleCompileKit, output: string) {
  const files: CompileKit['files'] = []
  for (const path of readdirSync(kit.directory, {
    recursive: true,
    encoding: 'utf8',
  }).sort()) {
    const source = join(kit.directory, path)
    // a swift module ships only with its textual interface, which every newer compiler reads
    if (
      !kitExtensions.has(extname(path)) ||
      path.endsWith('.private.swiftinterface') ||
      (path.endsWith('.swiftmodule') &&
        !existsSync(source.replace(/\.swiftmodule$/, '.swiftinterface'))) ||
      !statSync(source).isFile()
    )
      continue
    const target = join(output, path)
    mkdirSync(dirname(target), { recursive: true })
    // nitro-include links into the producer's staged packages; the kit holds their bytes
    copyFileSync(source, target)
    files.push({ path, sha256: sha256(target) })
  }
  const relocate = (value: string) => {
    const flag = value.replaceAll(kit.directory, kitToken)
    if (/(^|-I|-F)\//.test(flag))
      throw new Error('Unrelocatable One compile kit flag: ' + value)
    return flag
  }
  return {
    files,
    swiftFlags: kit.swiftFlags.map(relocate),
    nativeFlags: kit.nativeFlags.map(relocate),
    headers: kit.headers.map((header) => {
      const path = relative(kit.directory, header)
      if (!files.some((file) => file.path === path))
        throw new Error('One compile kit header outside the kit: ' + header)
      return path
    }),
  }
}

export function appleRuntimeManifest(directory: string) {
  const manifest: unknown = JSON.parse(
    readFileSync(join(directory, 'runtime.json'), 'utf8'),
  )
  if (!isManifest(manifest))
    throw new Error(
      `Install a One runtime slice in format ${runtimeFormat} at ${directory}`,
    )
  return manifest
}

export function readAppleRuntime(directory: string, sdk: AppleSDK, abi: string) {
  const root = resolve(directory)
  const manifest = appleRuntimeManifest(root)
  if (
    manifest.sdk !== sdk ||
    manifest.abi !== abi ||
    manifest.sdkGeneration !== generation
  )
    throw new Error(
      `Incompatible One runtime at ${root} for ${sdk}, ABI ${abi}, SDK ${generation}`,
    )
  if (sdk === 'macosx') {
    // runner-toolchain-platform: darwin
    const host = execFileSync('sw_vers', ['-productVersion'], { encoding: 'utf8' }).trim()
    const version = host.split('.').length === 2 ? host + '.0' : host
    if (!Bun.semver.satisfies(version, '>=' + manifest.deploymentTarget))
      throw new Error(
        `This One runtime requires macOS ${manifest.deploymentTarget} or later. This Mac runs macOS ${host}.`,
      )
  }
  // this executable compiles the program the runtime's engine runs, and Bun loads
  // only bytecode from its own revision; `bun --revision` prints version+shortsha
  const engineRevision = manifest.compilerRevision.split('+').at(-1) ?? ''
  if (!engineRevision || !Bun.revision.startsWith(engineRevision))
    throw new Error(
      `The One runtime at ${root} was built for Bun ${manifest.compilerRevision}, but ${process.execPath} is Bun ${Bun.revision}; pin host-bun-pins.json and bunEngine.ts to one Bun revision`,
    )
  const xcode = xcodeVersion()
  const producer = manifest.appleToolchain
  const compileKit =
    manifest.compileKit && readCompileKit(join(root, 'kit'), manifest.compileKit)
  // the kit's binary swiftmodules load only in the producer's compiler, and a compiler
  // rebuilding a textual interface drops the clang flags its importer needs. another
  // compiler gets the modules rebuilt once from interfaces that carry those flags
  function consumerCompileKit() {
    if (!compileKit) return
    const swift = swiftVersion(sdk)
    if (producer.swift === swift) return compileKit
    const flags = compileKit.swiftFlags
    const modules = join(
      root,
      'kit-modules',
      createHash('sha256').update(swift).digest('hex').slice(0, 16),
    )
    if (!existsSync(modules)) {
      const interfaceFlags = [
        ...flags.filter((flag) => flag.startsWith('-cxx-interoperability-mode=')),
        ...flags.flatMap((flag, index) =>
          flags[index - 1] === '-Xcc' ? ['-Xcc', flag] : [],
        ),
      ].join(' ')
      const pending = new Map(
        readdirSync(compileKit.directory)
          .filter((name) => name.endsWith('.swiftinterface'))
          .map((name) => [
            basename(name, '.swiftinterface'),
            readFileSync(join(compileKit.directory, name), 'utf8'),
          ]),
      )
      mkdirSync(dirname(modules), { recursive: true })
      const staging = mkdtempSync(modules + '.')
      try {
        while (pending.size) {
          // a mixed module re-exports its own clang module
          const ready = [...pending].find(([module, source]) =>
            [...source.matchAll(/^(?:@_exported )?import (\w+)$/gm)].every(
              ([, name]) => name === module || !pending.has(name!),
            ),
          )
          if (!ready) throw new Error('One runtime compile kit modules import each other')
          const [name, source] = ready
          const swiftInterface = join(staging, name + '.swiftinterface')
          writeFileSync(
            swiftInterface,
            source.replace(
              /^\/\/ swift-module-flags: .*$/m,
              (line) => line + ' ' + interfaceFlags,
            ),
          )
          execFileSync('xcrun', [
            '--sdk',
            sdk,
            'swiftc',
            '-frontend',
            '-compile-module-from-interface',
            '-module-name',
            name,
            swiftInterface,
            '-o',
            join(staging, name + '.swiftmodule'),
            '-sdk',
            appleSDKPath(sdk),
            '-target',
            appleTarget(sdk, manifest.deploymentTarget),
            '-module-cache-path',
            join(staging, 'module-cache'),
            '-I',
            staging,
            ...flags,
          ])
          pending.delete(name)
        }
        renameSync(staging, modules)
      } catch (error) {
        rmSync(staging, { recursive: true, force: true })
        // only publication can race another app building the same kit.
        if (pending.size || !existsSync(modules)) throw error
      }
    }
    return { ...compileKit, modules, swiftFlags: ['-I', modules, ...flags] }
  }
  if (
    xcode.localeCompare(producer.xcode, 'en', {
      numeric: true,
    }) < 0
  ) {
    throw new Error(`This One runtime requires Xcode ${producer.xcode} or newer`)
  }
  const resolveFile = verifyRuntimeFiles(root, manifest.files)
  function path(reference: FileReference) {
    return (reference.prefix ?? '') + resolveFile(reference)
  }
  function input(reference: LinkInput) {
    return typeof reference === 'string' ? reference : path(reference)
  }
  return {
    ...manifest,
    // only simulator link reuse needs the full toolchain fingerprint.
    get consumerToolchain() {
      return appleToolchain(sdk, xcode)
    },
    consumerCompileKit,
    sdkPath: appleSDKPath(sdk),
    compiler: process.execPath,
    engineObject: path(manifest.engineObject),
    hostScript: path(manifest.hostScript),
    sdkFacades: new Map(
      Object.entries(manifest.sdkFacades ?? {}).map(([name, reference]) => [
        name,
        path(reference),
      ]),
    ),
    imageTool: manifest.imageTool ? path(manifest.imageTool) : undefined,
    sdkSelection: manifest.sdkSelection.map(({ inputs, ...part }) => ({
      ...part,
      inputs: inputs.map(path),
    })),
    sdkSourceParts(framework: string): RuntimeSDKSource[] {
      const file = manifest.sdkSources[framework]
      return file ? readSDKSourceFile(path(file)).parts : []
    },
    sdkRuntimeSource: () => readSDKRuntimeSource(path(manifest.sdkRuntimeSource)),
    serviceInputs: new Map(
      Object.entries(manifest.serviceInputs).map(([name, files]) => [
        name,
        files.map(input),
      ]),
    ),
    groupInputs: manifest.groupInputs.map(({ inputs, otherwise, ...part }) => ({
      ...part,
      inputs: inputs.map(input),
      otherwise: otherwise.map(input),
    })),
    inputs: manifest.inputs.map(input),
    compileKit,
    swiftPackageLibrary: manifest.swiftPackageLibrary
      ? path(manifest.swiftPackageLibrary)
      : undefined,
  }
}

function readCompileKit(directory: string, kit: CompileKit) {
  for (const { path, sha256: expected } of kit.files)
    if (sha256(join(directory, path)) !== expected)
      throw new Error('One runtime compile kit file changed: ' + path)
  const resolveFlag = (flag: string) => flag.replaceAll(kitToken, directory)
  return {
    directory,
    modules: directory,
    swiftFlags: kit.swiftFlags.map(resolveFlag),
    nativeFlags: kit.nativeFlags.map(resolveFlag),
    headers: kit.headers.map((header) => join(directory, header)),
  }
}

export function readCoreABI(header: string) {
  const source = readFileSync(header, 'utf8')
  const major = source.match(/^#define PEACH_CORE_ABI_MAJOR (\d+)$/m)?.[1]
  const minor = source.match(/^#define PEACH_CORE_ABI_MINOR (\d+)$/m)?.[1]
  if (major === undefined || minor === undefined)
    throw new Error('Missing core ABI version')
  return major + '.' + minor
}
