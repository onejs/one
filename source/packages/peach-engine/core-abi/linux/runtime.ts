import { createHash } from 'node:crypto'
import {
  copyFileSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { jsonArray, jsonObject, jsonOneOf, jsonPattern } from '@one/native-engine/json'
import { oneRuntimePackageName } from '@one/native-engine/native-release'

const runtimeFormat = 1
const isArch = jsonOneOf(['x64', 'arm64'])
// the host executable carries the Bun engine and the host script; it loads the
// addon and the app bundle from its own directory
export const linuxRuntimeFiles = ['one-linux-host', 'peach-linux.node'] as const
const isRuntimeFileName = jsonOneOf(linuxRuntimeFiles)
const isSha256 = jsonPattern(/^[0-9a-f]{64}$/)
type LinuxRuntimeFile = { name: (typeof linuxRuntimeFiles)[number]; sha256: string }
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

function sha256(path: string) {
  return createHash('sha256').update(readFileSync(path)).digest('hex')
}

export function writeLinuxRuntime(
  destination: string,
  { arch, abi, build }: { arch: LinuxArch; abi: string; build: string },
) {
  const output = resolve(destination)
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(output + '-')
  try {
    const files = linuxRuntimeFiles.map((name) => {
      copyFileSync(join(build, name), join(staging, name))
      return { name, sha256: sha256(join(staging, name)) }
    })
    writeFileSync(
      join(staging, 'runtime.json'),
      JSON.stringify({
        format: runtimeFormat,
        arch,
        abi,
        files,
      } satisfies LinuxRuntimeManifest),
    )
    renameSync(staging, output)
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
  return output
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
  for (const { name, sha256: expected } of manifest.files) {
    if (sha256(join(directory, name)) !== expected)
      throw new Error('One runtime file changed: ' + name)
  }
  return manifest
}
