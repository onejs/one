import {
  detachBundleGlobalFooter,
  insertBundleGlobalFooter,
  readBundleGlobalFooter,
} from '@peach/globals/bundle-global-footer'
import type { NativeBuildOptions } from '@peach/globals'

// the version of each package in a bundle's graph as the app installed it. a
// device compiles a package's native side from that install, so a native seam
// follows this version. the bundler that read the install writes it as a
// footer; boot analysis reads it before any seam loads.
export type PackageVersions = Record<string, string>

// native choices travel with the install record and are applied to the engine
// config for each evaluation. the reserved key is not a package version.
export const NATIVE_BUILD_OPTIONS_KEY = '@peach/native-build-options'

export function readNativeBuildOptions(
  versions: PackageVersions | null,
): NativeBuildOptions {
  const wire = versions?.[NATIVE_BUILD_OPTIONS_KEY]
  if (wire === undefined) return {}
  const value: unknown = JSON.parse(wire)
  if (typeof value !== 'object' || value === null || Array.isArray(value))
    throw new Error('invalid native build options')
  const result: Record<string, Record<string, boolean>> = {}
  for (const [name, options] of Object.entries(value)) {
    if (
      !name ||
      typeof options !== 'object' ||
      options === null ||
      Array.isArray(options)
    )
      throw new Error('invalid native build options')
    const record: Record<string, boolean> = {}
    for (const [key, option] of Object.entries(options)) {
      if (!key || typeof option !== 'boolean')
        throw new Error('invalid native build options')
      record[key] = option
    }
    result[name] = record
  }
  return result
}

export const PACKAGE_VERSIONS_HEADER = 'X-Peach-Package-Versions'

const FOOTER = '__peachPackageVersions'

export function readPackageVersions(value: unknown): PackageVersions {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) {
    throw new Error('invalid package versions')
  }
  const versions: PackageVersions = {}
  for (const [name, version] of Object.entries(value)) {
    if (name.length === 0 || typeof version !== 'string' || version.length === 0) {
      throw new Error('invalid package versions')
    }
    versions[name] = version
  }
  return versions
}

// the packages whose compiled native image runs worklets on the app's ui runtime
export const WORKLET_PACKAGES = ['react-native-worklets', 'react-native-reanimated']

export function linksWorklets(versions: PackageVersions | null): boolean {
  return WORKLET_PACKAGES.some((name) => versions?.[name] !== undefined)
}

export function readPackageVersionsFooter(source: string): PackageVersions | null {
  const value = readBundleGlobalFooter(source, FOOTER)
  return value === null ? null : readPackageVersions(value)
}

export function insertPackageVersionsFooter(
  source: string,
  versions: PackageVersions,
): string {
  return insertBundleGlobalFooter(source, FOOTER, readPackageVersions(versions))
}

export function detachPackageVersionsFooter(source: string): {
  source: string
  versions: PackageVersions | null
} {
  const detached = detachBundleGlobalFooter(source, FOOTER)
  return {
    source: detached.source,
    versions: detached.value === null ? null : readPackageVersions(detached.value),
  }
}

// the installed react-native-worklets compiles its static feature flags from
// src/featureFlags/staticFlags.json plus the app manifest's `worklets` overrides.
// the producer that read the install records the resolved table beside the
// versions, keyed by the file it came from, so every app and runtime answers
// from what the app installed.
export const WORKLETS_STATIC_FLAGS_KEY = 'react-native-worklets/staticFlags.json'

export type WorkletsStaticFlags = Readonly<Record<string, boolean>>

function isFlagRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

// package defaults with the app manifest's overrides, as the native build resolves them.
export function resolveWorkletsStaticFlags(
  defaults: unknown,
  appManifest: unknown,
): string {
  if (!isFlagRecord(defaults)) throw new Error('Worklets static flags are malformed')
  const worklets = isFlagRecord(appManifest) ? appManifest.worklets : undefined
  const overrides = isFlagRecord(worklets) ? worklets.staticFeatureFlags : undefined
  if (overrides !== undefined && !isFlagRecord(overrides)) {
    throw new Error('Worklets static flag overrides are malformed')
  }
  const flags: Record<string, boolean> = {}
  for (const [name, value] of Object.entries({ ...defaults, ...overrides })) {
    flags[name] = String(value) === 'true'
  }
  return JSON.stringify(flags)
}

export function readWorkletsStaticFlags(
  versions: PackageVersions | null,
): WorkletsStaticFlags | null {
  const wire = versions?.[WORKLETS_STATIC_FLAGS_KEY]
  if (wire === undefined) return null
  const flags: unknown = JSON.parse(wire)
  if (!isFlagRecord(flags)) throw new Error('invalid Worklets static flags')
  const table: Record<string, boolean> = {}
  for (const [name, value] of Object.entries(flags)) {
    if (typeof value !== 'boolean') throw new Error('invalid Worklets static flags')
    table[name] = value
  }
  return table
}
