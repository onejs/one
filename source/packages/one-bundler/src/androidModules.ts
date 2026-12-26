import { existsSync, readdirSync, readFileSync, realpathSync, statSync } from 'node:fs'
import {
  dirname,
  extname,
  isAbsolute,
  join,
  leavesFolder,
  modulePath,
  posixSeparators,
  relative,
  resolve,
} from './hostPaths'
import { NON_SOURCE_DIRS } from './swiftPackageId'

export const ANDROID_MODULE_MANIFEST = 'one.android.json'

const MANIFEST_IGNORED_DIRS: ReadonlySet<string> = new Set([
  'node_modules',
  'build',
  'test',
  'tests',
  'androidTest',
  '__tests__',
])

const MAVEN_COORDINATE = /^([\w.-]+:[\w.-]+):([\w.-]+)$/

export interface AndroidModuleInputs {
  sources: string[]
  imported: string[]
  maven: string[]
  archives: string[]
}

export interface AndroidFileModule {
  moduleDir: string
  manifestPath?: string
  ownerLabel: string
  sources: string[]
  maven: { groupArtifact: string; version: string; coordinate: string }[]
  archives: string[]
  watchFiles: string[]
}

function canonicalPath(path: string) {
  return modulePath(existsSync(path) ? realpathSync(path) : resolve(path))
}

function readPackageName(manifestPath: string): string | undefined {
  try {
    const parsed: unknown = JSON.parse(readFileSync(manifestPath, 'utf8'))
    const name =
      parsed && typeof parsed === 'object' && 'name' in parsed ? parsed.name : undefined
    return typeof name === 'string' && name.trim() ? name.trim() : undefined
  } catch {
    return undefined
  }
}

// nearest package.json above `realFile` (before reaching `realRoot`) identifies an installed
// or workspace npm package so hashes and manifest lookups stay inside the owning package
export function owningAndroidPackage(
  realRoot: string,
  realFile: string,
): { root: string; name: string } | undefined {
  for (let dir = dirname(realFile); ; dir = dirname(dir)) {
    if (dir === realRoot) return undefined
    const manifest = join(dir, 'package.json')
    if (existsSync(manifest)) {
      const name = readPackageName(manifest)
      if (name) return { root: dir, name }
    }
    const parent = dirname(dir)
    if (parent === dir) return undefined
  }
}

function findEnclosingManifest(
  startDir: string,
  boundaryDir: string,
): string | undefined {
  for (let dir = startDir; ; dir = dirname(dir)) {
    const candidate = join(dir, ANDROID_MODULE_MANIFEST)
    if (existsSync(candidate)) return candidate
    if (dir === boundaryDir) return undefined
    const parent = dirname(dir)
    if (parent === dir) return undefined
  }
}

function parseManifest(
  manifestPath: string,
  ownerRoot: string,
  ownerLabel: string,
): {
  maven: { groupArtifact: string; version: string; coordinate: string }[]
  archives: string[]
} {
  let raw: unknown
  try {
    raw = JSON.parse(readFileSync(manifestPath, 'utf8'))
  } catch (error) {
    throw new Error(
      `${ownerLabel}: invalid JSON in ${ANDROID_MODULE_MANIFEST}: ${error instanceof Error ? error.message : String(error)}`,
    )
  }
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
    throw new Error(`${ownerLabel}: ${ANDROID_MODULE_MANIFEST} must be a JSON object`)
  }
  const unknown = Object.keys(raw).filter((key) => key !== 'dependencies')
  if (unknown.length) {
    throw new Error(
      `${ownerLabel}: unsupported key in ${ANDROID_MODULE_MANIFEST}: ${unknown.join(', ')}`,
    )
  }
  const rawDeps = 'dependencies' in raw ? raw.dependencies : undefined
  let deps: string[] = []
  if (rawDeps !== undefined) {
    if (
      !Array.isArray(rawDeps) ||
      !rawDeps.every(
        (entry): entry is string => typeof entry === 'string' && entry.trim().length > 0,
      )
    ) {
      throw new Error(
        `${ownerLabel}: dependencies in ${ANDROID_MODULE_MANIFEST} must be an array of non-empty strings`,
      )
    }
    deps = rawDeps
  }
  const moduleDir = dirname(manifestPath)
  const maven: { groupArtifact: string; version: string; coordinate: string }[] = []
  const archives: string[] = []
  for (const dependency of deps) {
    const coordinate = dependency.trim()
    const match = MAVEN_COORDINATE.exec(coordinate)
    if (match) {
      maven.push({ groupArtifact: match[1]!, version: match[2]!, coordinate })
      continue
    }
    if (['.aar', '.jar'].includes(extname(coordinate))) {
      if (isAbsolute(coordinate)) {
        throw new Error(
          `${ownerLabel}: Android archive path must be relative to ${ANDROID_MODULE_MANIFEST}: ${coordinate}`,
        )
      }
      const target = resolve(moduleDir, coordinate)
      if (leavesFolder(relative(ownerRoot, target))) {
        throw new Error(
          `${ownerLabel}: Android archive path must stay inside its package: ${coordinate}`,
        )
      }
      if (!existsSync(target)) {
        throw new Error(`${ownerLabel}: missing Android archive: ${coordinate}`)
      }
      archives.push(canonicalPath(target))
      continue
    }
    throw new Error(
      `${ownerLabel}: expected a Maven coordinate (group:artifact:version) or a relative .aar or .jar path: ${coordinate}`,
    )
  }
  return { maven, archives }
}

function isKotlinOrJavaFile(fullPath: string, name: string) {
  if (!/\.(?:kt|java)$/.test(name)) return false
  try {
    return statSync(fullPath).isFile()
  } catch {
    return false
  }
}

function collectSources(
  moduleDir: string,
  imported: string,
  recursive: boolean,
  appRoot: string,
) {
  const found = new Set([imported])
  const visit = (dir: string) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      if (entry.name.startsWith('.')) continue
      const full = join(dir, entry.name)
      if (entry.isDirectory()) {
        if (!recursive || MANIFEST_IGNORED_DIRS.has(entry.name)) continue
        if (dir === appRoot && NON_SOURCE_DIRS.has(entry.name)) continue
        if (
          existsSync(join(full, ANDROID_MODULE_MANIFEST)) ||
          (existsSync(join(full, 'package.json')) &&
            readPackageName(join(full, 'package.json')))
        )
          continue
        visit(full)
      } else if (isKotlinOrJavaFile(full, entry.name)) {
        found.add(canonicalPath(full))
      }
    }
  }
  visit(moduleDir)
  return [...found].sort()
}

export function androidModuleForFile(root: string, file: string): AndroidFileModule {
  const realRoot = canonicalPath(root)
  const realFile = canonicalPath(file)
  const pkg = owningAndroidPackage(realRoot, realFile)
  const ownerRoot = pkg ? pkg.root : realRoot
  const fileDir = dirname(realFile)
  const manifestPath = findEnclosingManifest(fileDir, ownerRoot)
  const moduleDir = manifestPath ? dirname(manifestPath) : fileDir
  const relModule = posixSeparators(relative(ownerRoot, moduleDir))
  const ownerLabel = pkg
    ? relModule
      ? `${pkg.name}/${relModule}`
      : pkg.name
    : relModule || '.'
  const { maven, archives } = manifestPath
    ? parseManifest(manifestPath, ownerRoot, ownerLabel)
    : { maven: [], archives: [] }
  const sources = collectSources(moduleDir, realFile, !!manifestPath, realRoot)
  const watchFiles = [
    ...new Set([...sources, ...(manifestPath ? [manifestPath] : []), ...archives]),
  ].sort()
  return { moduleDir, manifestPath, ownerLabel, sources, maven, archives, watchFiles }
}

export function discoverAndroidModules(
  root: string,
  importedKotlinFiles: readonly string[],
): AndroidModuleInputs | undefined {
  const imported = [
    ...new Set(
      importedKotlinFiles
        .filter((file) => file.endsWith('.kt'))
        .map((file) => canonicalPath(file)),
    ),
  ].sort()
  if (!imported.length) return undefined

  const sources = new Set<string>()
  const archives = new Set<string>()
  const maven = new Set<string>()
  const visitedModules = new Set<string>()

  for (const file of imported) {
    const mod = androidModuleForFile(root, file)
    sources.add(file)
    if (visitedModules.has(mod.moduleDir)) continue
    visitedModules.add(mod.moduleDir)
    for (const source of mod.sources) sources.add(source)
    for (const archive of mod.archives) archives.add(archive)
    for (const dep of mod.maven) maven.add(dep.coordinate)
  }

  return {
    sources: [...sources].sort(),
    imported,
    maven: [...maven].sort(),
    archives: [...archives].sort(),
  }
}
