import { readFileSync, statSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, isAbsolute, join, modulePath, resolve } from './hostPaths'

interface TsConfigResult {
  path: string
  config: {
    files?: string[]
    compilerOptions?: {
      baseUrl?: string
      paths?: Record<string, string[]>
      types?: string[]
    }
  }
  pathsBaseUrl: string
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function isFile(filePath: string): boolean {
  return statSync(filePath, { throwIfNoEntry: false })?.isFile() === true
}

function parseJsoncRecord(filePath: string): Record<string, unknown> {
  const parsed: unknown = Bun.JSONC.parse(readFileSync(filePath, 'utf8'))
  return isRecord(parsed) ? parsed : {}
}

export function resolveTsconfigExtends(
  fromConfigPath: string,
  specifier: string,
): string | null {
  if (specifier.startsWith('.') || isAbsolute(specifier)) {
    const base = resolve(dirname(fromConfigPath), specifier)
    for (const candidate of [base, `${base}.json`, join(base, 'tsconfig.json')]) {
      if (isFile(candidate)) return candidate
    }
    return null
  }
  const req = createRequire(fromConfigPath)
  for (const candidate of [
    specifier,
    `${specifier}.json`,
    `${specifier}/tsconfig.json`,
  ]) {
    try {
      const resolved = modulePath(req.resolve(candidate))
      if (isFile(resolved)) return resolved
    } catch {}
  }
  return null
}

function readExtendsSpecifiers(raw: Record<string, unknown>): string[] {
  const ext = raw.extends
  if (typeof ext === 'string') return [ext]
  if (Array.isArray(ext)) {
    return ext.filter((entry): entry is string => typeof entry === 'string')
  }
  return []
}

function substituteConfigDir(value: string, configDir: string): string {
  return value.replace(/\$\{configDir\}/g, configDir)
}

interface MergedCompilerOptions {
  baseUrl?: string
  paths?: Record<string, string[]>
  pathsBaseDir?: string
  files?: string[]
  types?: string[]
}

function mergeConfig(
  configPath: string,
  rootConfigDir: string,
  seen: Set<string>,
): MergedCompilerOptions {
  const normalized = resolve(configPath)
  if (seen.has(normalized)) return {}
  seen.add(normalized)

  const raw = parseJsoncRecord(normalized)
  const merged: MergedCompilerOptions = {}

  for (const specifier of readExtendsSpecifiers(raw)) {
    const parentPath = resolveTsconfigExtends(normalized, specifier)
    if (!parentPath) continue
    const parent = mergeConfig(parentPath, rootConfigDir, seen)
    if (parent.baseUrl !== undefined) merged.baseUrl = parent.baseUrl
    if (parent.files) merged.files = parent.files
    if (parent.types) merged.types = parent.types
    if (parent.paths !== undefined) {
      merged.paths = parent.paths
      merged.pathsBaseDir = parent.pathsBaseDir
    }
  }

  if (Array.isArray(raw.files))
    merged.files = raw.files
      .filter((file): file is string => typeof file === 'string')
      .map((file) =>
        resolve(dirname(normalized), substituteConfigDir(file, rootConfigDir)),
      )
  const compilerOptions = raw.compilerOptions
  if (isRecord(compilerOptions)) {
    if (Array.isArray(compilerOptions.types))
      merged.types = compilerOptions.types.filter(
        (type): type is string => typeof type === 'string',
      )
    const ownDir = dirname(normalized)
    if (typeof compilerOptions.baseUrl === 'string') {
      const substituted = substituteConfigDir(compilerOptions.baseUrl, rootConfigDir)
      merged.baseUrl = resolve(ownDir, substituted)
    }
    if (isRecord(compilerOptions.paths)) {
      const paths: Record<string, string[]> = {}
      for (const [key, value] of Object.entries(compilerOptions.paths)) {
        if (!Array.isArray(value)) continue
        const targets = value
          .filter((item): item is string => typeof item === 'string')
          .map((item) => substituteConfigDir(item, rootConfigDir))
        paths[key] = targets
      }
      merged.paths = paths
      merged.pathsBaseDir = ownDir
    }
  }

  return merged
}

export function getTsconfig(
  searchPath = process.cwd(),
  configName = 'tsconfig.json',
): TsConfigResult | null {
  let current = resolve(searchPath)
  if (isFile(current)) current = dirname(current)

  let configPath: string | null = null
  while (true) {
    const candidate = join(current, configName)
    if (isFile(candidate)) {
      configPath = candidate
      break
    }
    const parent = dirname(current)
    if (parent === current) break
    current = parent
  }
  if (!configPath) return null

  const rootDir = dirname(configPath)
  const merged = mergeConfig(configPath, rootDir, new Set())
  const pathsBaseUrl = merged.baseUrl ?? merged.pathsBaseDir ?? rootDir

  return {
    path: configPath,
    config: {
      ...(merged.files && { files: merged.files }),
      compilerOptions: {
        ...(merged.types && { types: merged.types }),
        ...(merged.baseUrl !== undefined ? { baseUrl: merged.baseUrl } : {}),
        ...(merged.paths !== undefined ? { paths: merged.paths } : {}),
      },
    },
    pathsBaseUrl,
  }
}

interface WildcardEntry {
  prefix: string
  suffix: string
  targets: string[]
}

export function createPathsMatcher(
  tsconfig: TsConfigResult,
): ((specifier: string) => string[]) | null {
  const compilerOptions = tsconfig.config.compilerOptions
  if (!compilerOptions) return null
  const { baseUrl, paths } = compilerOptions
  if (!baseUrl && !paths) return null

  const exact = new Map<string, string[]>()
  const wildcards: WildcardEntry[] = []

  if (paths) {
    for (const [pattern, targets] of Object.entries(paths)) {
      const starIndex = pattern.indexOf('*')
      if (starIndex === -1) {
        exact.set(pattern, targets)
      } else if (pattern.indexOf('*', starIndex + 1) === -1) {
        wildcards.push({
          prefix: pattern.slice(0, starIndex),
          suffix: pattern.slice(starIndex + 1),
          targets,
        })
      }
    }
    wildcards.sort(
      (a, b) => b.prefix.length - a.prefix.length || b.suffix.length - a.suffix.length,
    )
  }

  const pathsBase = tsconfig.pathsBaseUrl
  const resolveTarget = (target: string, base: string) =>
    isAbsolute(target) ? target : resolve(base, target)

  return (specifier: string): string[] => {
    if (
      specifier === '.' ||
      specifier === '..' ||
      specifier.startsWith('./') ||
      specifier.startsWith('../') ||
      isAbsolute(specifier)
    ) {
      return []
    }

    const exactTargets = exact.get(specifier)
    if (exactTargets) {
      return exactTargets.map((target) => resolveTarget(target, pathsBase))
    }

    for (const entry of wildcards) {
      if (
        specifier.length >= entry.prefix.length + entry.suffix.length &&
        specifier.startsWith(entry.prefix) &&
        specifier.endsWith(entry.suffix)
      ) {
        const matched = specifier.slice(
          entry.prefix.length,
          specifier.length - entry.suffix.length,
        )
        return entry.targets.map((target) =>
          resolveTarget(target.replace('*', matched), pathsBase),
        )
      }
    }

    if (baseUrl) {
      return [resolve(baseUrl, specifier)]
    }

    return []
  }
}
