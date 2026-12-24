import { createHash } from 'node:crypto'
import { copyFile, lstat, mkdir, mkdtemp, readFile, writeFile } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { removeRetrying, renameRetrying } from '@one/host-paths/files'
import { jsonObject, jsonPattern, jsonRecord } from '@one/native-engine/json'
import {
  nativeTargetSlices,
  oneRuntimePackageName,
} from '@one/native-engine/native-release'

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

const isSha256 = jsonPattern(/^[0-9a-f]{64}$/)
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

async function fileHash(path: string) {
  if (!(await lstat(path)).isFile()) throw new Error('Expected a runtime file: ' + path)
  const hash = createHash('sha256')
  for await (const chunk of Bun.file(path).stream()) hash.update(chunk)
  return hash.digest('hex')
}

function requireHostFiles(names: string[]) {
  const paths = new Set(names.map((name) => name.toLowerCase()))
  if (names.length !== paths.size) throw new Error('Duplicate One Windows runtime paths')
  for (const file of requiredFiles)
    if (!paths.has(file)) throw new Error(`Missing One Windows runtime file: ${file}`)
}

export async function writeWindowsRuntime(
  destination: string,
  host: string,
  abi: string,
  source: string,
) {
  const output = resolve(destination)
  const names = Array.from(new Bun.Glob('**/*').scanSync({ cwd: host, onlyFiles: true }))
    .map(posixSeparators)
    .filter(isRuntimeFile)
    .sort()
  requireHostFiles(names)
  await mkdir(dirname(output), { recursive: true })
  const staging = await mkdtemp(output + '-')
  try {
    const files: Record<string, string> = {}
    for (const name of names) {
      const file = join(staging, name)
      await mkdir(dirname(file), { recursive: true })
      await copyFile(join(host, name), file)
      files[name] = await fileHash(file)
    }
    await writeFile(
      join(staging, 'runtime.json'),
      JSON.stringify({
        format: 1,
        slice: nativeTargetSlices.windows,
        abi,
        source,
        files,
      }),
    )
    await renameRetrying(staging, output)
  } finally {
    await removeRetrying(staging, { recursive: true, force: true })
  }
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
  for (const name of files) {
    if ((await fileHash(join(directory, name))) !== manifest.files[name])
      throw new Error('One runtime file changed: ' + name)
  }
  return { source: manifest.source, files }
}
