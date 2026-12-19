import { existsSync, readFileSync, realpathSync, statSync } from 'node:fs'
import { dirname, join, relative, resolve } from 'node:path'
import { leavesFolder, posixSeparators } from '@one/host-paths'

type DesktopPlatform = 'macos' | 'linux'

const IOS_EXTENSIONS = ['.ios.tsx', '.ios.ts', '.ios.jsx', '.ios.js']
const OVERRIDE_EXTENSIONS = ['', '.tsx', '.ts', '.jsx', '.js']

const reactNativeRootCache = new Map<string, string | null>()

function reactNativeRootOf(importerFile: string): string | null {
  const start = dirname(importerFile)
  const cached = reactNativeRootCache.get(start)
  if (cached !== undefined) return cached
  let dir = start
  let found: string | null = null
  for (let i = 0; i < 12; i++) {
    const manifest = join(dir, 'package.json')
    if (existsSync(manifest)) {
      try {
        const pkg: unknown = JSON.parse(readFileSync(manifest, 'utf8'))
        if (
          pkg &&
          typeof pkg === 'object' &&
          'name' in pkg &&
          pkg.name === 'react-native'
        )
          found = realpathSync(dir)
      } catch {
        found = null
      }
      break
    }
    const parent = dirname(dir)
    if (parent === dir) break
    dir = parent
  }
  reactNativeRootCache.set(start, found)
  return found
}

function fileIfPresent(path: string): string | null {
  if (!existsSync(path)) return null
  try {
    return statSync(path).isFile() ? path : null
  } catch {
    return null
  }
}

const PLATFORM_MODULE = 'Libraries/Utilities/Platform'
const BARE_PLATFORM =
  /^react-native\/Libraries\/Utilities\/Platform(?:\.(?:js|ts|tsx|jsx))?$/

const relativePosix = (from: string, to: string) => posixSeparators(relative(from, to))

function isPackageEntry(importerFile: string, rnRoot: string): boolean {
  try {
    return relativePosix(rnRoot, realpathSync(importerFile)) === 'index.js'
  } catch {
    return false
  }
}

function isPlatformTarget(rnRoot: string, target: string): boolean {
  const rel = relativePosix(rnRoot, target).replace(/\.(tsx|ts|jsx|js)$/, '')
  return rel === PLATFORM_MODULE
}

function platformOverrideFile(
  platformRoot: string,
  platform: DesktopPlatform,
): string | null {
  return fileIfPresent(
    join(platformRoot, platform, 'react-native', PLATFORM_MODULE + '.js'),
  )
}

/**
 * The desktop platforms load react-native's iOS files, and only for importers
 * inside that package. React Native's own modules keep Platform.ios.js, so
 * Platform.OS stays ios there. The package entry and every importer outside
 * react-native get the Platform override, where OS is the desktop
 * platform. Returns an absolute file, or null to keep the normal resolver.
 */
export function desktopReactNativeFile(
  importerFile: string | undefined,
  source: string,
  platformRoot: string | null,
  platform: DesktopPlatform,
): string | null {
  if (BARE_PLATFORM.test(source)) {
    if (!platformRoot) return null
    if (importerFile) {
      const rnRoot = reactNativeRootOf(importerFile)
      if (rnRoot && !isPackageEntry(importerFile, rnRoot)) {
        const directory = dirname(importerFile)
        let inside: string
        try {
          inside = relativePosix(rnRoot, realpathSync(directory))
        } catch {
          inside = relativePosix(rnRoot, directory)
        }
        if (!leavesFolder(inside)) return null
      }
    }
    return platformOverrideFile(platformRoot, platform)
  }

  if (!importerFile || !source.startsWith('.')) return null
  const rnRoot = reactNativeRootOf(importerFile)
  if (!rnRoot) return null
  let importerReal: string
  try {
    importerReal = realpathSync(dirname(importerFile))
  } catch {
    return null
  }
  if (leavesFolder(relativePosix(rnRoot, importerReal))) return null

  const target = resolve(importerReal, source)
  // the package entry re-exports Platform. its importer is index.js, so the
  // public Platform is the override, while library files keep the ios one.
  const internalPlatform =
    isPlatformTarget(rnRoot, target) && !isPackageEntry(importerFile, rnRoot)
  if (platformRoot && !internalPlatform) {
    const overrideBase = join(
      platformRoot,
      platform,
      'react-native',
      relative(rnRoot, target),
    )
    for (const ext of OVERRIDE_EXTENSIONS) {
      const file = fileIfPresent(overrideBase + ext)
      if (file) return file
    }
  }
  for (const ext of IOS_EXTENSIONS) {
    const file = fileIfPresent(target + ext)
    if (file) return file
  }
  return null
}
