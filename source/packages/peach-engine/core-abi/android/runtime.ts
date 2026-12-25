import { createHash } from 'node:crypto'
import {
  chmodSync,
  copyFileSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import {
  jsonArray,
  jsonCount,
  jsonObject,
  jsonOneOf,
  jsonPattern,
  jsonRecord,
  jsonString,
} from '@one/native-engine/json'
import { oneRuntimePackageName } from '@one/native-engine/native-release'

const runtimeFormat = 5
const androidTargets = ['android', 'android-x86_64'] as const
const isTarget = jsonOneOf(androidTargets)
type FileReference = { file: number }
type ServiceLibrary = { name: string; url: string; sha256: string }
export type AndroidServiceLock = {
  files: ServiceLibrary[]
  groups: Record<string, number[]>
}

type AndroidRuntimeManifest = {
  format: typeof runtimeFormat
  target: AndroidRuntimeTarget
  abi: string
  ndk: string
  template: FileReference
  compiler: FileReference
  // arm64 only: Linux runs the arm64 compiler under user-mode qemu (androidCompilerCommand)
  emulator?: FileReference
  // the arm64 Linux a macOS host boots to run the compiler (linux-vm/kernel.ts)
  kernel: FileReference
  sysroot: (FileReference & { path: string })[]
  hosts: Record<string, FileReference>
  // the game libraries (world/libraries.ts) an app carries only when it uses them
  gameLibraries: Record<string, FileReference>
  // the host classes but for the androidLinkedServices, which each have their own
  // classes compiled linked to their Google library and unlinked
  classes: FileReference
  services: Record<string, { linked: FileReference; unlinked: FileReference }>
  serviceLock: AndroidServiceLock
  archives: FileReference[]
  // the Nitro add-on and the Nitro and react-android versions it links
  nitro: FileReference & { version: string; reactNative: string }
  files: { name: string; sha256: string }[]
  features: string[]
}
const isSysrootPath = jsonPattern(/^system\/[\w./-]+$/)
const isRuntimeFileName = jsonPattern(/^\d+-[a-zA-Z0-9_.-]+$/)
const isSha256 = jsonPattern(/^[0-9a-f]{64}$/)

function isFileReference(value: unknown): value is FileReference {
  return jsonObject(value) && jsonCount(value.file)
}

function isSysrootEntry(value: unknown): value is FileReference & { path: string } {
  return isFileReference(value) && 'path' in value && isSysrootPath(value.path)
}

function isNitroEntry(value: unknown): value is AndroidRuntimeManifest['nitro'] {
  return (
    isFileReference(value) &&
    'version' in value &&
    jsonString(value.version) &&
    'reactNative' in value &&
    jsonString(value.reactNative)
  )
}

function isServiceEntry(
  value: unknown,
): value is AndroidRuntimeManifest['services'][string] {
  return (
    jsonObject(value) && isFileReference(value.linked) && isFileReference(value.unlinked)
  )
}

const isServiceName = jsonPattern(/^[\w.-]+\.(aar|jar)$/)
const isRepositoryUrl = jsonPattern(
  /^https:\/\/(?:dl\.google\.com\/dl\/android|repo\.maven\.apache\.org)\/maven2\/(?:[\w-][\w.-]*\/)+[\w.-]+\.(aar|jar)$/,
)

export function isAndroidServiceLock(value: unknown): value is AndroidServiceLock {
  return (
    jsonObject(value) &&
    jsonArray(
      value.files,
      (file): file is ServiceLibrary =>
        jsonObject(file) &&
        isServiceName(file.name) &&
        isRepositoryUrl(file.url) &&
        isSha256(file.sha256),
    ) &&
    jsonRecord(value.groups, (group): group is number[] => jsonArray(group, jsonCount))
  )
}

function isRuntimeFile(value: unknown): value is { name: string; sha256: string } {
  return jsonObject(value) && isRuntimeFileName(value.name) && isSha256(value.sha256)
}

function isManifest(value: unknown): value is AndroidRuntimeManifest {
  return (
    jsonObject(value) &&
    value.format === runtimeFormat &&
    isTarget(value.target) &&
    jsonString(value.abi) &&
    jsonString(value.ndk) &&
    isFileReference(value.template) &&
    isFileReference(value.compiler) &&
    (value.target === 'android'
      ? isFileReference(value.emulator)
      : value.emulator === undefined) &&
    isFileReference(value.kernel) &&
    jsonArray(value.sysroot, isSysrootEntry) &&
    jsonRecord(value.hosts, isFileReference) &&
    jsonRecord(value.gameLibraries, isFileReference) &&
    isFileReference(value.classes) &&
    jsonRecord(value.services, isServiceEntry) &&
    isAndroidServiceLock(value.serviceLock) &&
    jsonArray(value.archives, isFileReference) &&
    isNitroEntry(value.nitro) &&
    jsonArray(value.files, isRuntimeFile) &&
    jsonArray(value.features, jsonString)
  )
}

export type AndroidRuntimeTarget = (typeof androidTargets)[number]

export function androidRuntimePackageName(
  target: AndroidRuntimeTarget,
  reactNative = false,
) {
  return oneRuntimePackageName(
    (target === 'android' ? 'android-arm64' : 'android-x86_64') +
      (reactNative ? '-react-native' : ''),
  )
}

export const androidABI = (target: AndroidRuntimeTarget) =>
  target === 'android' ? 'arm64-v8a' : 'x86_64'

// a host library links the features named in its key, sorted and joined by '+'; 'plain' links none
export const androidHostKey = (features: readonly string[]) =>
  features.length ? [...features].sort().join('+') : 'plain'

function sha256(path: string) {
  return createHash('sha256').update(readFileSync(path)).digest('hex')
}

export function writeAndroidRuntime(
  destination: string,
  runtime: Pick<
    AndroidRuntimeManifest,
    'target' | 'abi' | 'ndk' | 'features' | 'serviceLock'
  > & {
    template: string
    compiler: string
    emulator: string | undefined
    kernel: string
    sysroot: string
    sysrootFiles: readonly string[]
    hosts: Readonly<Record<string, string>>
    gameLibraries: Readonly<Record<string, string>>
    classes: string
    services: Readonly<Record<string, { linked: string; unlinked: string }>>
    archives: readonly string[]
    nitro: { library: string; version: string; reactNative: string }
  },
) {
  const output = resolve(destination)
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(output + '-')
  const files: AndroidRuntimeManifest['files'] = []
  const saveFile = (path: string, name = basename(path)) => {
    const index = files.length
    const stored = index + '-' + name.replace(/[^a-zA-Z0-9_.-]/g, '_')
    copyFileSync(path, join(staging, stored))
    files.push({ name: stored, sha256: sha256(join(staging, stored)) })
    return { file: index }
  }
  try {
    const manifest: AndroidRuntimeManifest = {
      format: runtimeFormat,
      target: runtime.target,
      abi: runtime.abi,
      ndk: runtime.ndk,
      template: saveFile(runtime.template),
      compiler: saveFile(runtime.compiler, 'bun'),
      ...(runtime.emulator ? { emulator: saveFile(runtime.emulator) } : {}),
      kernel: saveFile(runtime.kernel),
      sysroot: runtime.sysrootFiles.map((path) => ({
        ...saveFile(join(runtime.sysroot, path)),
        path,
      })),
      hosts: Object.fromEntries(
        Object.entries(runtime.hosts).map(([key, path]) => [key, saveFile(path)]),
      ),
      gameLibraries: Object.fromEntries(
        Object.entries(runtime.gameLibraries).map(([key, path]) => [key, saveFile(path)]),
      ),
      classes: saveFile(runtime.classes),
      services: Object.fromEntries(
        Object.entries(runtime.services).map(([name, { linked, unlinked }]) => [
          name,
          { linked: saveFile(linked), unlinked: saveFile(unlinked) },
        ]),
      ),
      serviceLock: runtime.serviceLock,
      archives: runtime.archives.map((path) => saveFile(path)),
      nitro: {
        ...saveFile(runtime.nitro.library),
        version: runtime.nitro.version,
        reactNative: runtime.nitro.reactNative,
      },
      features: runtime.features,
      files,
    }
    writeFileSync(join(staging, 'runtime.json'), JSON.stringify(manifest))
    renameSync(staging, output)
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
  return output
}

// a Linux x86_64 host runs the x86_64 Android Bun natively through the bionic loader, with
// the library path scoped to that one command, and the arm64 one under user-mode qemu
export function androidCompilerCommand(
  sysroot: string,
  bun: string,
  emulator: string | undefined,
): [string, ...string[]] {
  return emulator
    ? [emulator, '-L', sysroot, bun]
    : [
        '/usr/bin/env',
        'LD_LIBRARY_PATH=' + join(sysroot, 'system/lib64'),
        join(sysroot, 'system/bin/linker64'),
        bun,
      ]
}

export function androidRuntimeManifest(directory: string) {
  const manifest: unknown = JSON.parse(
    readFileSync(join(directory, 'runtime.json'), 'utf8'),
  )
  if (!isManifest(manifest))
    throw new Error(
      `Install a One Android runtime slice in format ${runtimeFormat} at ${directory}`,
    )
  return manifest
}

export function readAndroidRuntime(
  directory: string,
  target: AndroidRuntimeTarget,
  abi: string,
  work: string,
  linuxVM: string,
) {
  const root = resolve(directory)
  const manifest = androidRuntimeManifest(root)
  if (manifest.target !== target || manifest.abi !== abi)
    throw new Error(`Incompatible One runtime at ${root} for ${target}, ABI ${abi}`)
  const files = manifest.files.map(({ name, sha256: expected }) => {
    const path = join(root, name)
    if (sha256(path) !== expected) throw new Error('One runtime file changed: ' + name)
    return path
  })
  function path({ file }: FileReference) {
    const found = files[file]
    if (!found) throw new Error('Invalid One runtime file reference')
    return found
  }
  // the compiler loads its bionic libraries from a system tree: on Linux through
  // androidCompilerCommand, in the macOS VM through the kernel, which executes its linker
  const sysroot = join(work, 'android-sysroot')
  rmSync(sysroot, { recursive: true, force: true })
  for (const entry of manifest.sysroot) {
    const target = join(sysroot, entry.path)
    mkdirSync(dirname(target), { recursive: true })
    copyFileSync(path(entry), target)
    chmodSync(target, 0o755)
  }
  const compiler: [string, ...string[]] =
    process.platform === 'darwin'
      ? [linuxVM, path(manifest.kernel), sysroot, path(manifest.compiler)]
      : androidCompilerCommand(
          sysroot,
          path(manifest.compiler),
          manifest.emulator && path(manifest.emulator),
        )
  return {
    ...manifest,
    template: path(manifest.template),
    compiler,
    hosts: new Map(
      Object.entries(manifest.hosts).map(([key, file]) => [key, path(file)]),
    ),
    gameLibraries: new Map(
      Object.entries(manifest.gameLibraries).map(([key, file]) => [key, path(file)]),
    ),
    classes: path(manifest.classes),
    services: new Map(
      Object.entries(manifest.services).map(([name, { linked, unlinked }]) => [
        name,
        { linked: path(linked), unlinked: path(unlinked) },
      ]),
    ),
    archives: manifest.archives.map(path),
    nitro: { ...manifest.nitro, library: path(manifest.nitro) },
  }
}
