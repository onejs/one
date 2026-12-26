import { lstatSync } from 'node:fs'
import { readFile } from 'node:fs/promises'
import { join } from 'node:path'
import { modulePath } from '@one/bundler/host-paths'
import { jsonObject, jsonPattern, jsonRecord } from '@one/native-engine/json'
import {
  nativeTargetSlices,
  oneRuntimePackageName,
} from '@one/native-engine/native-release'
import {
  copyRuntimeFile,
  isSha256,
  verifyRuntimeFiles,
  writeRuntime,
} from '../build/runtime-files'

export const windowsHostExecutable = 'one-windows-host.exe'
export const windowsRuntimePackage = oneRuntimePackageName(nativeTargetSlices.windows)

const requiredFiles = [
  windowsHostExecutable,
  'peach-windows.node',
  'resources.pri',
  'dxcompiler.dll',
  'dxil.dll',
  'icudtl.dat',
]
const deploymentFile =
  /\.(?:dll|exe|node|pri|winmd|manifest|mui|xbf|dat|png|jpe?g|gif|bmp|ico)$/i
const licenseFile = /^(?:DXC-LICENSE-[\w-]+|LICENSE|ThirdPartyNotices)\.txt$/i

function isRuntimeFile(path: string) {
  return (
    path.split('/').every((part) => /^[\w-][\w.-]*$/.test(part) && !part.endsWith('.')) &&
    (deploymentFile.test(path) || licenseFile.test(path))
  )
}

const isGitTree = jsonPattern(/^[0-9a-f]{40}$/)
// source is the git tree of the source the runtime was built from
type WindowsRuntime = { abi: string; source: string; files: Record<string, string> }

function readRuntime(value: unknown): WindowsRuntime {
  if (
    !jsonObject(value) ||
    value.format !== 1 ||
    value.slice !== nativeTargetSlices.windows ||
    typeof value.abi !== 'string' ||
    !isGitTree(value.source) ||
    !jsonRecord(value.files, isSha256) ||
    !Object.keys(value.files).every(isRuntimeFile)
  )
    throw new Error('Invalid One Windows runtime manifest')
  return { abi: value.abi, source: value.source, files: value.files }
}

function requireHostFiles(names: string[]) {
  const paths = new Set(names.map((name) => name.toLowerCase()))
  if (names.length !== paths.size) throw new Error('Duplicate One Windows runtime paths')
  for (const file of requiredFiles)
    if (!paths.has(file)) throw new Error(`Missing One Windows runtime file: ${file}`)
}

export function writeWindowsRuntime(
  destination: string,
  host: string,
  abi: string,
  source: string,
) {
  const names = Array.from(new Bun.Glob('**/*').scanSync({ cwd: host, onlyFiles: true }))
    .map(modulePath)
    .filter(isRuntimeFile)
    .sort()
  requireHostFiles(names)
  return writeRuntime(destination, (staging) => {
    const files: Record<string, string> = {}
    for (const name of names)
      files[name] = copyRuntimeFile(staging, name, join(host, name)).sha256
    return { format: 1, slice: nativeTargetSlices.windows, abi, source, files }
  })
}

export async function verifyWindowsRuntime(directory: string, abi: string) {
  const manifest = readRuntime(
    JSON.parse(await readFile(join(directory, 'runtime.json'), 'utf8')),
  )
  if (manifest.abi !== abi)
    throw new Error(
      `Incompatible One Windows runtime at ${directory} for core ABI ${abi}`,
    )
  const files = Object.keys(manifest.files)
  requireHostFiles(files)
  verifyRuntimeFiles(
    directory,
    files.map((name) => {
      const path = join(directory, name)
      if (!lstatSync(path).isFile()) throw new Error('Expected a runtime file: ' + path)
      return { name, sha256: manifest.files[name] }
    }),
  )
  return { source: manifest.source, files }
}
