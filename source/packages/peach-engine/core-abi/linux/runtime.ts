import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { jsonArray, jsonObject, jsonOneOf } from '@one/native-engine/json'
import { oneRuntimePackageName } from '@one/native-engine/native-release'
import {
  copyRuntimeFile,
  isSha256,
  verifyRuntimeFiles,
  writeRuntime,
  type RuntimeFile,
} from '../build/runtime-files'

const runtimeFormat = 1
const isArch = jsonOneOf(['x64', 'arm64'])
// the host executable carries the Bun engine and the host script; it loads the
// addon and the app bundle from its own directory
export const linuxRuntimeFiles = ['one-linux-host', 'peach-linux.node'] as const
const isRuntimeFileName = jsonOneOf(linuxRuntimeFiles)
type LinuxRuntimeFile = RuntimeFile<(typeof linuxRuntimeFiles)[number]>
type LinuxRuntimeManifest = {
  format: typeof runtimeFormat
  arch: LinuxArch
  abi: string
  files: LinuxRuntimeFile[]
}

function isRuntimeFile(value: unknown): value is LinuxRuntimeFile {
  return jsonObject(value) && isRuntimeFileName(value.name) && isSha256(value.sha256)
}

function isManifest(value: unknown): value is LinuxRuntimeManifest {
  return (
    jsonObject(value) &&
    value.format === runtimeFormat &&
    isArch(value.arch) &&
    typeof value.abi === 'string' &&
    jsonArray(value.files, isRuntimeFile)
  )
}

export type LinuxArch = 'x64' | 'arm64'

export function linuxArch(arch: string = process.arch): LinuxArch {
  if (!isArch(arch)) throw new Error('One requires Linux x64 or arm64')
  return arch
}

export function linuxRuntimePackageName(arch: LinuxArch) {
  return oneRuntimePackageName('linux-' + arch)
}

export function writeLinuxRuntime(
  destination: string,
  { arch, abi, build }: { arch: LinuxArch; abi: string; build: string },
) {
  return writeRuntime(
    destination,
    (staging) =>
      ({
        format: runtimeFormat,
        arch,
        abi,
        files: linuxRuntimeFiles.map((name) =>
          copyRuntimeFile(staging, name, join(build, name)),
        ),
      }) satisfies LinuxRuntimeManifest,
  )
}

export function linuxRuntimeManifest(directory: string) {
  const manifest: unknown = JSON.parse(
    readFileSync(join(directory, 'runtime.json'), 'utf8'),
  )
  if (!isManifest(manifest))
    throw new Error(
      `Install a One Linux runtime slice in format ${runtimeFormat} at ${directory}`,
    )
  const names = new Set(manifest.files.map((file) => file.name))
  if (
    manifest.files.length !== linuxRuntimeFiles.length ||
    !linuxRuntimeFiles.every((name) => names.has(name))
  )
    throw new Error('The Linux runtime must contain one host and one addon')
  return manifest
}

export function verifyLinuxRuntime(directory: string, abi: string) {
  const manifest = linuxRuntimeManifest(directory)
  if (manifest.abi !== abi)
    throw new Error(`Incompatible One Linux runtime at ${directory} for core ABI ${abi}`)
  verifyRuntimeFiles(directory, manifest.files)
  return manifest
}
