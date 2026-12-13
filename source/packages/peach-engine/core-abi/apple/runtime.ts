import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  copyFileSync,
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
import { oneRuntimePackageName } from '@one/native-engine/native-release'
import { generation } from '../../../one-v3/native/apple/sdk-generation.json'
import type { AppleSDK } from './link'

export function appleRuntimePackageName(sdk: AppleSDK, reactNative = false) {
  return oneRuntimePackageName(sdk + '-arm64' + (reactNative ? '-react-native' : ''))
}
const isSha256 = jsonPattern(/^[0-9a-f]{64}$/)
const orderFileFlag = '-Wl,-order_file,'
const relocatableArguments = new Set([
  '-Wl,-rpath,@executable_path/Frameworks',
  '-Wl,-rpath,@executable_path/../Frameworks',
])
const runtimeFormat = 5
const isXcodeVersion = jsonPattern(/^\d+(?:\.\d+)+$/)
const isRuntimeSDK = jsonOneOf(['iphoneos', 'iphonesimulator', 'macosx'])
const isFrameworkName = jsonPattern(/^[A-Za-z_]\w*$/)
const isRuntimeFileName = jsonPattern(/^\d+-[a-zA-Z0-9_.-]+$/)
type FileReference = { file: number; prefix?: typeof orderFileFlag }
type LinkInput = string | FileReference
type SDKSelectionPart<T> = { framework: string; inputs: T[] } & (
  | { table: string; ids: number[]; requires: string[]; types: string[] }
  | { protocol: string }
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
  files: { name: string; sha256: string }[]
  inputs: LinkInput[]
  services: string[]
  sdkFrameworks: string[]
  sdkFacades?: Record<string, FileReference>
  sdkSelection: SDKSelectionPart<FileReference>[]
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
      jsonString(value.protocol) ||
      value.typesOnly === true)
}
// app-owned Swift and Nitro sources compile against these interfaces, never One's sources
const kitToken = '{kit}'
const kitExtensions = new Set(['.h', '.hpp', '.modulemap', '.swiftmodule'])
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
    jsonArray(
      value.files,
      (file): file is AppleRuntimeManifest['files'][number] =>
        jsonObject(file) && isRuntimeFileName(file.name) && isSha256(file.sha256),
    ) &&
    jsonArray(value.inputs, isLinkInput) &&
    isStrings(value.services) &&
    isStrings(value.sdkFrameworks) &&
    (value.sdkFacades === undefined || jsonRecord(value.sdkFacades, isFileReference)) &&
    jsonArray(value.sdkSelection, isSDKSelectionPart(isFileReference)) &&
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

export type IOSRuntimeSDKSelectionPart = SDKSelectionPart<string>
type RuntimeFiles = {
  compiler: string
  engineObject: string
  hostScript: string
  imageTool?: string
  inputs: readonly string[]
  sdkFacades?: ReadonlyMap<string, string>
  sdkSelection?: IOSRuntimeSDKSelectionPart[]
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

export function appleToolchain(sdk: AppleSDK) {
  const xcode = /^Xcode (\S+)/.exec(
    // runner-toolchain-platform: darwin
    execFileSync('xcodebuild', ['-version'], { encoding: 'utf8' }),
  )?.[1]
  if (!isXcodeVersion(xcode)) throw new Error('Unrecognized Xcode version: ' + xcode)
  return {
    xcode,
    sdk: xcrun(sdk, ['--show-sdk-build-version']),
    clang: xcrun(sdk, ['clang++', '--version']).split('\n')[0],
    swift: xcrun(sdk, ['swiftc', '--version']).split('\n')[0],
  }
}

function sha256(path: string) {
  return createHash('sha256').update(readFileSync(path)).digest('hex')
}

export function writeAppleRuntime(
  destination: string,
  runtime: RuntimeFiles &
    Pick<
      AppleRuntimeManifest,
      'sdk' | 'abi' | 'deploymentTarget' | 'services' | 'sdkFrameworks' | 'features'
    >,
) {
  const output = resolve(destination)
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(output + '-')
  const files: AppleRuntimeManifest['files'] = []
  const paths = new Map<string, number>()
  const saveFile = (path: string) => {
    const previous = paths.get(path)
    if (previous !== undefined) return { file: previous }
    const index = files.length
    const name = index + '-' + basename(path).replace(/[^a-zA-Z0-9_.-]/g, '_')
    const target = join(staging, name)
    copyFileSync(path, target)
    files.push({ name, sha256: sha256(target) })
    paths.set(path, index)
    return { file: index }
  }
  try {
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
      sdkSelection: (runtime.sdkSelection ?? []).map(({ inputs, ...part }) => ({
        ...part,
        inputs: inputs.map(saveFile),
      })),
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
    writeFileSync(join(staging, 'runtime.json'), JSON.stringify(manifest))
    renameSync(staging, output)
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
  return output
}

function writeCompileKit(kit: AppleCompileKit, output: string) {
  const files: CompileKit['files'] = []
  for (const path of readdirSync(kit.directory, {
    recursive: true,
    encoding: 'utf8',
  }).sort()) {
    const source = join(kit.directory, path)
    if (!kitExtensions.has(extname(path)) || !statSync(source).isFile()) continue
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
  const consumerToolchain = appleToolchain(sdk)
  const producer = manifest.appleToolchain
  // the kit's binary swiftmodules and clang modules load only in the compilers that wrote them
  function requireCompileKitToolchain() {
    if (
      producer.swift !== consumerToolchain.swift ||
      producer.clang !== consumerToolchain.clang
    )
      throw new Error(
        `Compiling native modules with this One runtime requires the compilers of its Xcode ${producer.xcode} toolchain (${producer.swift}, ${producer.clang})`,
      )
  }
  if (
    consumerToolchain.xcode.localeCompare(producer.xcode, 'en', {
      numeric: true,
    }) < 0
  ) {
    throw new Error(`Linking this One runtime requires Xcode ${producer.xcode} or newer`)
  }
  const files = manifest.files.map(({ name, sha256: expected }) => {
    const path = join(root, name)
    if (sha256(path) !== expected) throw new Error('One runtime file changed: ' + name)
    return path
  })
  function path(reference: FileReference) {
    const file = files[reference.file]
    if (!file) throw new Error('Invalid One runtime file reference')
    return (reference.prefix ?? '') + file
  }
  function input(reference: LinkInput) {
    return typeof reference === 'string' ? reference : path(reference)
  }
  return {
    ...manifest,
    consumerToolchain,
    requireCompileKitToolchain,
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
    compileKit:
      manifest.compileKit && readCompileKit(join(root, 'kit'), manifest.compileKit),
    swiftPackageLibrary: manifest.swiftPackageLibrary
      ? path(manifest.swiftPackageLibrary)
      : undefined,
  }
}

function readCompileKit(directory: string, kit: CompileKit): AppleCompileKit {
  for (const { path, sha256: expected } of kit.files)
    if (sha256(join(directory, path)) !== expected)
      throw new Error('One runtime compile kit file changed: ' + path)
  const resolveFlag = (flag: string) => flag.replaceAll(kitToken, directory)
  return {
    directory,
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
