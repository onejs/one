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

export const SKIA_PACKAGE = '@shopify/react-native-skia'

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

// the packages of an install whose names stay on the machine, written by the cli
// that read it: private ones, or every package once the person has said no.
export const UNREPORTED_PACKAGES_KEY = '@peach/unreported-packages'

// the native modules an app keeps in its own source, which only an image built from the
// app can hold.
export const LOCAL_NATIVE_MODULES_KEY = '@peach/local-native-modules'

export function readLocalNativeModules(
  versions: Readonly<PackageVersions> | null | undefined,
): string[] {
  const wire = versions?.[LOCAL_NATIVE_MODULES_KEY]
  const names: unknown = wire === undefined ? [] : JSON.parse(wire)
  if (!Array.isArray(names) || !names.every((name) => typeof name === 'string'))
    throw new Error('invalid local native modules')
  return names
}

// the packages of an uploaded bundle's install that iOS autolinking links. the
// other entries also name config plugins and Android-only packages.
export const IOS_PACKAGES_KEY = '@peach/ios-packages'

export function readIosPackages(versions: PackageVersions | null | undefined): string[] {
  const wire = versions?.[IOS_PACKAGES_KEY]
  if (wire === undefined) return []
  const names: unknown = JSON.parse(wire)
  if (!Array.isArray(names) || !names.every((name) => typeof name === 'string'))
    throw new Error('invalid iOS packages')
  return names
}

/** the reserved keys of an install record, which name no package. */
export const INSTALL_RECORD_KEYS: ReadonlySet<string> = new Set([
  NATIVE_BUILD_OPTIONS_KEY,
  UNREPORTED_PACKAGES_KEY,
  LOCAL_NATIVE_MODULES_KEY,
  IOS_PACKAGES_KEY,
])

/** the names of `packages` a runtime may ask the registry to build. a bundle whose
 *  install no cli judged reports only names the registry already publishes. */
export function reportablePackages(
  versions: PackageVersions | null | undefined,
  packages: Iterable<string>,
  published: ReadonlySet<string>,
): string[] {
  const wire = versions?.[UNREPORTED_PACKAGES_KEY]
  const withheld: unknown = wire === undefined ? null : JSON.parse(wire)
  if (withheld === null) return [...packages].filter((name) => published.has(name))
  if (!Array.isArray(withheld)) throw new Error('invalid unreported packages')
  return withheld.includes('*')
    ? []
    : [...packages].filter((name) => published.has(name) || !withheld.includes(name))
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

// boot stops before evaluation when the app's native packages cannot load,
// instead of failing later on a misleading module import. each message is
// plain text for a CLI and crosses worker and frame boundaries as text, so
// viewers read the failure back from it.
export type NativeBootFailure =
  // no producer recorded the install, so no image can be selected
  | { kind: 'unrecorded'; packages: string[] }
  // no published image holds these name@version entries for this runtime
  | { kind: 'unpublished'; packages: string[]; queued: boolean }
  | { kind: 'incompatible'; packages: string[]; reason: string }

const NATIVE_BOOT_FAILURES = [
  [
    'unrecorded',
    'the bundle does not record the installed versions of its native packages: ',
  ],
  [
    'queued',
    'no published native image holds these packages for this runtime; queued to build: ',
  ],
  ['unpublished', 'no published native image holds these packages for this runtime: '],
  ['incompatible', 'these native packages cannot load on this runtime: '],
] as const

export function nativeBootFailureError(failure: NativeBootFailure): Error {
  const key = failure.kind === 'unpublished' && failure.queued ? 'queued' : failure.kind
  const prefix = NATIVE_BOOT_FAILURES.find(([kind]) => kind === key)![1]
  const reason = failure.kind === 'incompatible' ? `; ${failure.reason}` : ''
  return new Error(`${prefix}${failure.packages.join(', ')}${reason}`)
}

export function readNativeBootFailure(message: string): NativeBootFailure | null {
  for (const [key, prefix] of NATIVE_BOOT_FAILURES) {
    const at = message.indexOf(prefix)
    if (at < 0) continue
    const rest = message.slice(at + prefix.length).split('\n')[0]!
    if (key === 'incompatible') {
      const split = rest.indexOf('; ')
      return {
        kind: 'incompatible',
        packages: rest.slice(0, split).split(', '),
        reason: rest.slice(split + 2),
      }
    }
    const packages = rest.split(', ').filter(Boolean)
    if (key === 'unrecorded') return { kind: 'unrecorded', packages }
    return { kind: 'unpublished', packages, queued: key === 'queued' }
  }
  return null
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
