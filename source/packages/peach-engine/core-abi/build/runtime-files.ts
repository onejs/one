import { copyFileSync, mkdirSync, mkdtempSync, writeFileSync } from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'
import { removeRetryingSync, renameRetryingSync } from '@one/bundler/host-files'
import { jsonObject, jsonPattern } from '../../../one-native-engine/src/json'
import { sha256 } from './file-hash'

export type RuntimeFile<Name extends string = string> = { name: Name; sha256: string }
export const isSha256 = jsonPattern(/^[0-9a-f]{64}$/)
const isRuntimeFileName = jsonPattern(/^\d+-[a-zA-Z0-9_.-]+$/)

export function isRuntimeFile(value: unknown): value is RuntimeFile {
  return jsonObject(value) && isRuntimeFileName(value.name) && isSha256(value.sha256)
}

export function writeRuntime(
  destination: string,
  populate: (staging: string) => { format: number },
) {
  const output = resolve(destination)
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(output + '-')
  try {
    const manifest = populate(staging)
    writeFileSync(join(staging, 'runtime.json'), JSON.stringify(manifest))
    renameRetryingSync(staging, output)
  } finally {
    removeRetryingSync(staging, { recursive: true, force: true })
  }
  return output
}

export function copyRuntimeFile<Name extends string>(
  staging: string,
  name: Name,
  source: string,
): RuntimeFile<Name> {
  const target = join(staging, name)
  if (name.includes('/')) mkdirSync(dirname(target), { recursive: true })
  copyFileSync(source, target)
  return { name, sha256: sha256(target) }
}

export function indexedRuntimeFiles(staging: string) {
  const files: RuntimeFile[] = []
  const paths = new Map<string, number>()
  function saveFile(path: string, name = basename(path)) {
    const previous = paths.get(path)
    if (previous !== undefined) return { file: previous }
    const file = files.length
    const stored = file + '-' + name.replace(/[^a-zA-Z0-9_.-]/g, '_')
    files.push(copyRuntimeFile(staging, stored, path))
    paths.set(path, file)
    return { file }
  }
  return { files, saveFile }
}

export function verifyRuntimeFiles(directory: string, files: readonly RuntimeFile[]) {
  const paths = files.map(({ name, sha256: expected }) => {
    const path = join(directory, name)
    if (sha256(path) !== expected) throw new Error('One runtime file changed: ' + name)
    return path
  })
  return ({ file }: { file: number }) => {
    const path = paths[file]
    if (!path) throw new Error('Invalid One runtime file reference')
    return path
  }
}
