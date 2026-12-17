import { readFileSync, statSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, isAbsolute, join, resolve, sep } from 'node:path'
import {
  captureResolutionInputs,
  packageResolutionDirectories,
  type LibraryBuildInputs,
} from './library-inputs'

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function isFile(filePath: string): boolean {
  return statSync(filePath, { throwIfNoEntry: false })?.isFile() === true
}

function resolveExtendsConfig(fromFile: string, specifier: string): string | null {
  if (specifier.startsWith('.') || isAbsolute(specifier)) {
    const base = resolve(dirname(fromFile), specifier)
    for (const candidate of [base, `${base}.json`, join(base, 'tsconfig.json')]) {
      if (isFile(candidate)) return candidate
    }
    return null
  }
  const req = createRequire(fromFile)
  for (const candidate of [
    specifier,
    `${specifier}.json`,
    `${specifier}/tsconfig.json`,
  ]) {
    try {
      const resolved = req.resolve(candidate)
      if (isFile(resolved)) return resolved
    } catch {}
  }
  return null
}

function parseJsonc(raw: string): unknown {
  if (typeof Bun !== 'undefined' && Bun.JSONC) return Bun.JSONC.parse(raw)
  let out = ''
  let inString = false
  let escaped = false
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i]!
    const next = raw[i + 1]
    if (inString) {
      out += ch
      if (escaped) escaped = false
      else if (ch === '\\') escaped = true
      else if (ch === '"') inString = false
      continue
    }
    if (ch === '"') {
      inString = true
      out += ch
      continue
    }
    if (ch === '/' && next === '/') {
      while (i < raw.length && raw[i] !== '\n') i++
      out += '\n'
      continue
    }
    if (ch === '/' && next === '*') {
      i += 2
      while (i < raw.length && !(raw[i] === '*' && raw[i + 1] === '/')) i++
      i++
      continue
    }
    out += ch
  }
  return JSON.parse(out.replace(/,\s*([}\]])/g, '$1'))
}

function readExtendsSpecifiers(tsconfigFile: string): string[] {
  const parsed: unknown = parseJsonc(readFileSync(tsconfigFile, 'utf8'))
  if (!isRecord(parsed)) return []
  const extendsValue = parsed.extends
  if (typeof extendsValue === 'string') return [extendsValue]
  if (Array.isArray(extendsValue)) {
    return extendsValue.filter((value): value is string => typeof value === 'string')
  }
  return []
}

// esbuild discovers tsconfig per input, except inside node_modules. cache only
// within one inspection so a newly added nearer config cannot stay invisible.
export function nearestCompilerConfigs(inputs: Iterable<string>): Set<string> {
  const directories = new Map<string, string | undefined>()
  const configs = new Set<string>()
  for (const input of inputs) {
    if (!/\.[cm]?[jt]sx?$/.test(input)) continue
    const path = resolve(input)
    if (path.split(sep).includes('node_modules')) continue
    let directory = dirname(path)
    const visited: string[] = []
    let config: string | undefined
    while (true) {
      if (directories.has(directory)) {
        config = directories.get(directory)
        break
      }
      visited.push(directory)
      const candidate = join(directory, 'tsconfig.json')
      if (statSync(candidate, { throwIfNoEntry: false })?.isFile()) {
        config = candidate
        break
      }
      const parent = dirname(directory)
      if (parent === directory) break
      directory = parent
    }
    for (const directory of visited) directories.set(directory, config)
    if (config) configs.add(config)
  }
  return configs
}

export async function compilerConfigInputs(
  inputs: Iterable<string>,
  resolution: { packageRoot: string; snapshot: LibraryBuildInputs },
): Promise<string[]> {
  const configs = nearestCompilerConfigs(inputs)
  const visited = new Set<string>()
  const queue = [...configs]
  const { packageRoot, snapshot } = resolution
  while (queue.length > 0) {
    const configFile = resolve(queue.shift()!)
    if (visited.has(configFile)) continue
    visited.add(configFile)
    configs.add(configFile)
    captureResolutionInputs(dirname(configFile), packageRoot, snapshot)
    const specifiers = readExtendsSpecifiers(configFile)
    for (const directory of packageResolutionDirectories(configFile, specifiers)) {
      captureResolutionInputs(directory, packageRoot, snapshot)
    }
    for (const specifier of specifiers) {
      const extended = resolveExtendsConfig(configFile, specifier)
      if (extended && !visited.has(extended)) {
        queue.push(extended)
      }
    }
  }
  return [...configs]
}
