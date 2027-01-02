// generic native app identity: the values an installed iOS/Android binary
// carries, read from the app's own native project (`Info.plist` resolved
// against the selected Xcode build settings, or a completed Android app manifest
// merger output), so a simulator tenant reports the selected native build.
//
// identity travels in a bundle footer or response header. the one updates
// receipt travels only in the response header so publisher JavaScript stays
// unchanged. tenant boot validates both before evaluation and clears the realm
// store when neither carries identity.

import { findBundleFooter } from '@peach/globals/bundle-global-footer'
import { nativeAppIdentityFromAndroidManifest } from './android-app-identity'
import {
  isAndroidManifestPermissions,
  type AndroidManifestPermission,
} from './androidGradleContract'
export {
  applyNativeAppIdentity,
  applyNativeRootModuleName,
  getAppliedNativeAppIdentity,
  getNativeRootModuleName,
  NATIVE_APP_IDENTITY_HEADER,
} from './applied-native-app-identity'
import { readStatusBarInfoPlist } from './applied-native-app-identity'
import { isRecord } from './is-record'
import {
  includeAllAppIconNames,
  legacyPlistIconFiles,
  resolveNativeAppIconArtwork,
  resolveNativeBundleIcons,
  isNativeAppIconArtwork,
  readNativeAppIconArtwork,
  type NativeAppIconArtwork,
} from './nativeAppIconContract'
import { parseOpenStepPlist, type PlistDict } from './openstep-plist'
import {
  XCODE_APP_CLIP_PRODUCT_TYPE,
  xcodeTargetMemberVisitor,
  xcodePathResolver,
} from './xcode-target-members'

export type NativeAppIdentityPlatform = 'ios' | 'android'

export function notificationServicePrincipal(plist: Record<string, unknown>) {
  const extension = plist.NSExtension
  return isRecord(extension) &&
    extension.NSExtensionPointIdentifier === 'com.apple.usernotifications.service'
    ? nonEmptyString(extension.NSExtensionPrincipalClass)
    : null
}

export interface NativeOneUpdatesReceipt {
  enabled: boolean
  url: string | null
  runtimeVersion: string | null
  embeddedManifestJson: string | null
}

export interface NativeAppIdentity {
  // the user-facing name (iOS bundle name or a resolved Android app label).
  applicationName: string | null
  // the literal CFBundleDisplayName, without a bundle-name fallback.
  applicationDisplayName?: string
  // the module the app delegate starts react native with
  // (`startReactNativeWithModuleName:`, `self.moduleName =`); ios runs that
  // registered component, never whichever registered last.
  rootModuleName?: string
  // the processed ARGB integer from RCTRootViewBackgroundColor.
  rootViewBackgroundColor?: number
  // UIDesignRequiresCompatibility: UIKit draws its pre-liquid-glass chrome.
  // carried only when the plist sets it true.
  designRequiresCompatibility?: true
  // initial UIKit visibility and the owner of subsequent status bar preferences.
  statusBarHidden?: boolean
  viewControllerBasedStatusBarAppearance?: boolean
  // the Info.plist's UIApplicationSceneManifest, null when it declares none;
  // absent when the identity was not read from a plist.
  sceneManifest?: Record<string, unknown> | null
  // the build SDK stamp: literal DTPlatformVersion, or the compiler's SDK for source projects.
  dtPlatformVersion?: string
  // CFBundleName, which CFNetwork stamps into the default User-Agent and iOS's
  // own prompts use (the ASWebAuthenticationSession consent alert); distinct
  // from the display name. absent in footers built before it was carried.
  bundleName?: string
  // CFBundleShortVersionString; null when the app declares none (iOS 3 era apps).
  appVersion: string | null
  buildVersion: string | null
  bundleIdentifier: string
  platform: NativeAppIdentityPlatform
  // declarations from the selected app manifest merger output; install-time
  // SDK filtering belongs to the evaluation's device, not the bundle builder.
  androidManifestPermissions?: readonly AndroidManifestPermission[]
  // the merged manifest's uses-sdk targetSdkVersion, application supportsRtl and
  // usesCleartextTraffic, which the app's compiled Kotlin modules read from its package
  androidTargetSdk?: number
  androidSupportsRtl?: true
  androidUsesCleartextTraffic?: true
  // the application meta-data one prebuild stamps for native.app.photoLibrary.addOnly.
  // carried only from the completed merger output when the value is literal true.
  androidPhotoLibraryAddOnly?: true
  permissionUsageDescriptions?: Readonly<Record<string, unknown>>
  // every top-level entry the app's Info.plist declares, its strings' build
  // settings resolved, for native code that reads its own plist keys.
  infoPlist?: Readonly<Record<string, InfoPlistValue>>
  googleSignIn?: Readonly<Record<string, unknown>>
  urlQuerySchemes?: readonly unknown[]
  appIntentIdentifiers?: readonly string[]
  backgroundTaskIdentifiers?: readonly string[]
  backgroundModes?: readonly string[]
  supportedInterfaceOrientations?: readonly string[]
  ipadSupportedInterfaceOrientations?: readonly string[]
  deviceFamilies?: readonly number[]
  defaultScreenOrientationMask?: string
  // ordered, resolved keychain groups from the selected signing entitlement input.
  keychainAccessGroups?: readonly string[]
  applicationGroups?: readonly string[]
  // the entitled iCloud containers in order; SwiftData syncs with the first.
  cloudKitContainers?: readonly string[]
  siriEntitled?: boolean
  healthKitEntitled?: boolean
  pushEntitled?: boolean
  shareIntoAppGroupId?: string
  rtcAppGroupIdentifier?: string
  screenShareExtensionBundleId?: string
  alternateIconNames?: readonly string[]
  bundleIcons?: Readonly<Record<string, unknown>>
  appIconArtwork?: NativeAppIconArtwork
  // resolved Reanimated compile flags from the native build inputs.
  reanimatedStaticFeatureFlags?: Readonly<Record<string, boolean>>
  // one updates configuration travels only in response metadata, never in guest
  // code or inferred from JavaScript build flags.
  oneUpdates?: NativeOneUpdatesReceipt
}

/** a signed project that names no app group has none; without this the group is unknown. */
export const NO_APPLICATION_GROUPS: { applicationGroups: string[] } = {
  applicationGroups: [],
}

export function simulatorAppIdentifierPrefix(team: string | undefined) {
  return `${team || 'FAKETEAMID'}.`
}

export function readSigningEntitlements(
  dictionary: unknown,
  resolve: (value: string) => string | null,
) {
  if (!isRecord(dictionary))
    throw new Error('native app entitlements are not a dictionary')
  // xcode expands a setting nothing defines to an empty string, and a group or
  // container left empty is not entitled; it never fails the build.
  const named = (groups: unknown[]) =>
    groups.flatMap((group) => {
      const value = typeof group === 'string' ? resolve(group) : null
      return value && !/\$[({]/.test(value) ? [value] : []
    })
  const read = (key: string) => {
    const groups = dictionary[key]
    if (groups === undefined) return undefined
    if (!Array.isArray(groups)) throw new Error(`${key} is not an array`)
    return named(groups)
  }
  const accessGroups = read('keychain-access-groups')
  const applicationGroups = read('com.apple.security.application-groups')
  const containers = dictionary['com.apple.developer.icloud-container-identifiers']
  const cloudKitContainers = Array.isArray(containers) ? named(containers) : []
  // signing adds the private default before app groups, even without keychain sharing.
  const identifier = dictionary['application-identifier']
  if (identifier !== undefined && typeof identifier !== 'string')
    throw new Error('application-identifier is not a string')
  const applicationIdentifier =
    identifier ??
    (applicationGroups?.length
      ? named(['$(AppIdentifierPrefix)$(CFBundleIdentifier)'])[0]
      : undefined)
  // ios lets an app name its keychain-access-groups, then its application
  // identifier, then its application groups
  const keychainAccessGroups =
    accessGroups || applicationIdentifier !== undefined
      ? [
          ...new Set([
            ...(accessGroups ?? []),
            ...(applicationIdentifier ? [applicationIdentifier] : []),
            ...(applicationGroups ?? []),
          ]),
        ]
      : undefined
  return {
    siriEntitled: dictionary['com.apple.developer.siri'] === true,
    healthKitEntitled: dictionary['com.apple.developer.healthkit'] === true,
    pushEntitled: nonEmptyString(dictionary['aps-environment']) !== null,
    ...(keychainAccessGroups === undefined ? {} : { keychainAccessGroups }),
    ...(applicationGroups === undefined ? {} : { applicationGroups }),
    ...(cloudKitContainers.length ? { cloudKitContainers } : {}),
  }
}

export type NativeAppIdentityFiles = Record<string, string>

const NATIVE_APP_IDENTITY_PREFIX = 'globalThis.__sootsimNativeAppIdentity='
const METRO_MODULE_PATHS_PREFIX = 'globalThis.__sootsimModulePaths='

function nonEmptyString(value: unknown): string | null {
  return typeof value === 'string' && value.length > 0 ? value : null
}

export function isNativeAppIdentity(value: unknown): value is NativeAppIdentity {
  if (!isRecord(value)) return false
  for (const key of ['statusBarHidden', 'viewControllerBasedStatusBarAppearance']) {
    if (value[key] !== undefined && typeof value[key] !== 'boolean') return false
  }
  if (
    value.sceneManifest !== undefined &&
    value.sceneManifest !== null &&
    !isRecord(value.sceneManifest)
  )
    return false
  const oneUpdates = value.oneUpdates
  if (
    oneUpdates !== undefined &&
    (!isRecord(oneUpdates) ||
      typeof oneUpdates.enabled !== 'boolean' ||
      (oneUpdates.url !== null && typeof oneUpdates.url !== 'string') ||
      (oneUpdates.runtimeVersion !== null &&
        typeof oneUpdates.runtimeVersion !== 'string') ||
      (oneUpdates.embeddedManifestJson !== null &&
        typeof oneUpdates.embeddedManifestJson !== 'string') ||
      (oneUpdates.enabled &&
        (typeof oneUpdates.url !== 'string' ||
          oneUpdates.url.length === 0 ||
          typeof oneUpdates.runtimeVersion !== 'string' ||
          oneUpdates.runtimeVersion.length === 0)))
  ) {
    return false
  }
  if (
    value.dtPlatformVersion !== undefined &&
    typeof value.dtPlatformVersion !== 'string'
  )
    return false
  if (
    value.androidManifestPermissions !== undefined &&
    !isAndroidManifestPermissions(value.androidManifestPermissions)
  )
    return false
  if (
    value.androidPhotoLibraryAddOnly !== undefined &&
    value.androidPhotoLibraryAddOnly !== true
  )
    return false
  if (
    value.androidTargetSdk !== undefined &&
    (typeof value.androidTargetSdk !== 'number' ||
      !Number.isInteger(value.androidTargetSdk) ||
      value.androidTargetSdk <= 0)
  )
    return false
  if (value.androidSupportsRtl !== undefined && value.androidSupportsRtl !== true)
    return false
  if (
    value.androidUsesCleartextTraffic !== undefined &&
    value.androidUsesCleartextTraffic !== true
  )
    return false
  if (value.googleSignIn !== undefined && !isRecord(value.googleSignIn)) return false
  if (value.bundleIcons !== undefined && !isRecord(value.bundleIcons)) return false
  const descriptions = value.permissionUsageDescriptions
  if (
    value.reanimatedStaticFeatureFlags !== undefined &&
    (!isRecord(value.reanimatedStaticFeatureFlags) ||
      !Object.values(value.reanimatedStaticFeatureFlags).every(
        (flag) => typeof flag === 'boolean',
      ))
  )
    return false
  if (descriptions !== undefined && !isRecord(descriptions)) return false
  if (
    value.infoPlist !== undefined &&
    (!isRecord(value.infoPlist) ||
      !Object.values(value.infoPlist).every(isInfoPlistValue))
  )
    return false
  if (value.urlQuerySchemes !== undefined && !Array.isArray(value.urlQuerySchemes))
    return false
  if (
    value.appIntentIdentifiers !== undefined &&
    (!Array.isArray(value.appIntentIdentifiers) ||
      !value.appIntentIdentifiers.every((identifier) => typeof identifier === 'string'))
  )
    return false
  if (
    value.backgroundTaskIdentifiers !== undefined &&
    (!Array.isArray(value.backgroundTaskIdentifiers) ||
      !value.backgroundTaskIdentifiers.every(
        (identifier) => typeof identifier === 'string',
      ))
  )
    return false
  if (
    value.backgroundModes !== undefined &&
    (!Array.isArray(value.backgroundModes) ||
      !value.backgroundModes.every((mode) => typeof mode === 'string'))
  )
    return false
  for (const groups of [
    value.keychainAccessGroups,
    value.applicationGroups,
    value.cloudKitContainers,
  ]) {
    if (
      groups !== undefined &&
      (!Array.isArray(groups) ||
        !groups.every(
          (group) =>
            typeof group === 'string' && group.length > 0 && !/\$[({]/.test(group),
        ))
    )
      return false
  }
  if (
    value.healthKitEntitled !== undefined &&
    typeof value.healthKitEntitled !== 'boolean'
  )
    return false
  if (value.siriEntitled !== undefined && typeof value.siriEntitled !== 'boolean')
    return false
  if (value.pushEntitled !== undefined && typeof value.pushEntitled !== 'boolean')
    return false
  if (
    value.shareIntoAppGroupId !== undefined &&
    typeof value.shareIntoAppGroupId !== 'string'
  )
    return false
  if (
    value.rtcAppGroupIdentifier !== undefined &&
    typeof value.rtcAppGroupIdentifier !== 'string'
  )
    return false
  if (
    value.screenShareExtensionBundleId !== undefined &&
    typeof value.screenShareExtensionBundleId !== 'string'
  )
    return false
  if (
    value.applicationDisplayName !== undefined &&
    typeof value.applicationDisplayName !== 'string'
  )
    return false
  if (value.rootModuleName !== undefined && typeof value.rootModuleName !== 'string')
    return false
  if (
    value.rootViewBackgroundColor !== undefined &&
    (typeof value.rootViewBackgroundColor !== 'number' ||
      !Number.isInteger(value.rootViewBackgroundColor))
  )
    return false
  if (
    value.designRequiresCompatibility !== undefined &&
    value.designRequiresCompatibility !== true
  )
    return false
  for (const orientations of [
    value.supportedInterfaceOrientations,
    value.ipadSupportedInterfaceOrientations,
  ]) {
    if (
      orientations !== undefined &&
      (!Array.isArray(orientations) ||
        !orientations.every((orientation) => typeof orientation === 'string'))
    )
      return false
  }
  if (
    value.deviceFamilies !== undefined &&
    (!Array.isArray(value.deviceFamilies) ||
      !value.deviceFamilies.every(
        (family) => typeof family === 'number' && Number.isInteger(family) && family > 0,
      ))
  )
    return false
  if (
    value.defaultScreenOrientationMask !== undefined &&
    typeof value.defaultScreenOrientationMask !== 'string'
  )
    return false
  if (value.appIconArtwork !== undefined && !isNativeAppIconArtwork(value.appIconArtwork))
    return false
  const platform = value.platform
  if (
    value.alternateIconNames !== undefined &&
    (!Array.isArray(value.alternateIconNames) ||
      !value.alternateIconNames.every((name) => typeof name === 'string'))
  )
    return false
  if (platform !== 'ios' && platform !== 'android') return false
  const applicationName = value.applicationName
  if (applicationName !== null && nonEmptyString(applicationName) === null) return false
  if (value.bundleName !== undefined && nonEmptyString(value.bundleName) === null)
    return false
  if (value.appVersion !== null && nonEmptyString(value.appVersion) === null) return false
  if (nonEmptyString(value.bundleIdentifier) === null) return false
  const buildVersion = nonEmptyString(value.buildVersion)
  if (platform === 'ios') return value.buildVersion === null || buildVersion !== null
  return buildVersion !== null && /^[1-9][0-9]*$/.test(buildVersion)
}

// read a host-supplied identity. absent/null clears it; a present value that is
// neither is a contract violation the caller must not paper over.
export function readNativeAppIdentity(value: unknown): NativeAppIdentity | null {
  if (value === undefined || value === null) return null
  if (!isNativeAppIdentity(value)) {
    throw new Error('native app identity is malformed')
  }
  return {
    applicationName: value.applicationName,
    ...(value.applicationDisplayName === undefined
      ? {}
      : { applicationDisplayName: value.applicationDisplayName }),
    ...(value.rootModuleName === undefined
      ? {}
      : { rootModuleName: value.rootModuleName }),
    ...(value.rootViewBackgroundColor === undefined
      ? {}
      : { rootViewBackgroundColor: value.rootViewBackgroundColor }),
    ...(value.designRequiresCompatibility === undefined
      ? {}
      : { designRequiresCompatibility: value.designRequiresCompatibility }),
    ...(value.statusBarHidden === undefined
      ? {}
      : { statusBarHidden: value.statusBarHidden }),
    ...(value.viewControllerBasedStatusBarAppearance === undefined
      ? {}
      : {
          viewControllerBasedStatusBarAppearance:
            value.viewControllerBasedStatusBarAppearance,
        }),
    ...(value.sceneManifest === undefined ? {} : { sceneManifest: value.sceneManifest }),
    ...(value.dtPlatformVersion === undefined
      ? {}
      : { dtPlatformVersion: value.dtPlatformVersion }),
    ...(value.bundleName === undefined ? {} : { bundleName: value.bundleName }),
    appVersion: value.appVersion,
    buildVersion: value.buildVersion,
    bundleIdentifier: value.bundleIdentifier,
    platform: value.platform,
    ...(value.reanimatedStaticFeatureFlags === undefined
      ? {}
      : { reanimatedStaticFeatureFlags: { ...value.reanimatedStaticFeatureFlags } }),
    ...(value.appIconArtwork === undefined
      ? {}
      : { appIconArtwork: readNativeAppIconArtwork(value.appIconArtwork) }),
    ...(value.alternateIconNames === undefined
      ? {}
      : { alternateIconNames: [...value.alternateIconNames] }),
    ...(value.bundleIcons === undefined
      ? {}
      : { bundleIcons: structuredClone(value.bundleIcons) }),
    ...(value.androidManifestPermissions === undefined
      ? {}
      : {
          androidManifestPermissions: value.androidManifestPermissions.map(
            (permission) => ({ ...permission }),
          ),
        }),
    ...(value.androidPhotoLibraryAddOnly === undefined
      ? {}
      : { androidPhotoLibraryAddOnly: value.androidPhotoLibraryAddOnly }),
    ...(value.androidTargetSdk === undefined
      ? {}
      : { androidTargetSdk: value.androidTargetSdk }),
    ...(value.androidSupportsRtl === undefined
      ? {}
      : { androidSupportsRtl: value.androidSupportsRtl }),
    ...(value.androidUsesCleartextTraffic === undefined
      ? {}
      : { androidUsesCleartextTraffic: value.androidUsesCleartextTraffic }),
    ...(value.googleSignIn === undefined
      ? {}
      : { googleSignIn: structuredClone(value.googleSignIn) }),
    ...(value.permissionUsageDescriptions === undefined
      ? {}
      : {
          permissionUsageDescriptions: { ...value.permissionUsageDescriptions },
        }),
    ...(value.infoPlist === undefined
      ? {}
      : { infoPlist: structuredClone(value.infoPlist) }),
    ...(value.appIntentIdentifiers === undefined
      ? {}
      : { appIntentIdentifiers: [...value.appIntentIdentifiers] }),
    ...(value.backgroundTaskIdentifiers === undefined
      ? {}
      : { backgroundTaskIdentifiers: [...value.backgroundTaskIdentifiers] }),
    ...(value.supportedInterfaceOrientations === undefined
      ? {}
      : {
          supportedInterfaceOrientations: [...value.supportedInterfaceOrientations],
        }),
    ...(value.ipadSupportedInterfaceOrientations === undefined
      ? {}
      : {
          ipadSupportedInterfaceOrientations: [
            ...value.ipadSupportedInterfaceOrientations,
          ],
        }),
    ...(value.deviceFamilies === undefined
      ? {}
      : { deviceFamilies: [...value.deviceFamilies] }),
    ...(value.defaultScreenOrientationMask === undefined
      ? {}
      : { defaultScreenOrientationMask: value.defaultScreenOrientationMask }),
    ...(value.backgroundModes === undefined
      ? {}
      : { backgroundModes: [...value.backgroundModes] }),
    ...(value.keychainAccessGroups === undefined
      ? {}
      : { keychainAccessGroups: [...value.keychainAccessGroups] }),
    ...(value.applicationGroups === undefined
      ? {}
      : { applicationGroups: [...value.applicationGroups] }),
    ...(value.cloudKitContainers === undefined
      ? {}
      : { cloudKitContainers: [...value.cloudKitContainers] }),
    ...(value.healthKitEntitled === undefined
      ? {}
      : { healthKitEntitled: value.healthKitEntitled }),
    ...(value.siriEntitled === undefined ? {} : { siriEntitled: value.siriEntitled }),
    ...(value.pushEntitled === undefined ? {} : { pushEntitled: value.pushEntitled }),
    ...(value.shareIntoAppGroupId === undefined
      ? {}
      : { shareIntoAppGroupId: value.shareIntoAppGroupId }),
    ...(value.rtcAppGroupIdentifier === undefined
      ? {}
      : { rtcAppGroupIdentifier: value.rtcAppGroupIdentifier }),
    ...(value.screenShareExtensionBundleId === undefined
      ? {}
      : { screenShareExtensionBundleId: value.screenShareExtensionBundleId }),
    ...(value.urlQuerySchemes === undefined
      ? {}
      : { urlQuerySchemes: [...value.urlQuerySchemes] }),
    ...(value.oneUpdates === undefined
      ? {}
      : {
          oneUpdates: {
            enabled: value.oneUpdates.enabled,
            url: value.oneUpdates.url,
            runtimeVersion: value.oneUpdates.runtimeVersion,
            embeddedManifestJson: value.oneUpdates.embeddedManifestJson,
          },
        }),
  }
}

// response metadata carries binary configuration without changing guest bytes.
export function createNativeAppIdentityHeader(identity: NativeAppIdentity): string {
  return encodeURIComponent(JSON.stringify(readNativeAppIdentity(identity)))
}

function equalIdentityValues(left: unknown, right: unknown): boolean {
  if (left === right) return true
  if (Array.isArray(left) && Array.isArray(right)) {
    return (
      left.length === right.length &&
      left.every((value, index) => equalIdentityValues(value, right[index]))
    )
  }
  if (!isRecord(left) || !isRecord(right)) return false
  const keys = Object.keys(left)
  return (
    keys.length === Object.keys(right).length &&
    keys.every(
      (key) => Object.hasOwn(right, key) && equalIdentityValues(left[key], right[key]),
    )
  )
}

export function readNativeAppIdentityHeader(header: string): NativeAppIdentity {
  let value: unknown
  try {
    value = JSON.parse(decodeURIComponent(header))
  } catch {
    throw new Error('native app identity response header is malformed')
  }
  const identity = readNativeAppIdentity(value)
  if (!identity) throw new Error('native app identity response header is malformed')
  return identity
}

export function readNativeAppIdentityFromBundle(
  source: string,
  header: string | null,
): NativeAppIdentity | null {
  const footer = readNativeAppIdentityFooter(source)
  if (header === null) return readNativeAppIdentity(footer)
  const identity = readNativeAppIdentityHeader(header)
  const footerIdentity = footer ? readNativeAppIdentity(footer) : null
  const headerBase = { ...identity, oneUpdates: undefined }
  const footerBase = footerIdentity && { ...footerIdentity, oneUpdates: undefined }
  if (footerIdentity && !equalIdentityValues(headerBase, footerBase)) {
    throw new Error('native app identity response header conflicts with bundle footer')
  }
  return identity
}

// read a processed iOS Info.plist dictionary (such as a Swift main bundle's
// packed Info.plist when no Xcode project footer was built) into NativeAppIdentity.
export function readNativeAppIdentityFromInfoPlistDictionary(
  dictionary: unknown,
): NativeAppIdentity | null {
  if (!isRecord(dictionary)) return null
  const bundleIdentifier = nonEmptyString(dictionary.CFBundleIdentifier)
  const appVersion = nonEmptyString(dictionary.CFBundleShortVersionString)
  const buildVersion = nonEmptyString(dictionary.CFBundleVersion)
  if (!bundleIdentifier) return null

  const bundleName = nonEmptyString(dictionary.CFBundleName) ?? undefined
  const applicationDisplayName =
    nonEmptyString(dictionary.CFBundleDisplayName) ?? undefined
  const applicationName = applicationDisplayName ?? bundleName ?? null

  const permissionUsageDescriptions: Record<string, unknown> = {}
  for (const [key, value] of Object.entries(dictionary)) {
    if (
      /^NS.*UsageDescription$/.test(key) ||
      key === 'NSLocationTemporaryUsageDescriptionDictionary'
    ) {
      permissionUsageDescriptions[key] = value
    }
  }
  const infoPlist = readInfoPlistValues(dictionary, (value) => value)

  const icons = dictionary.CFBundleIcons
  const alternates = isRecord(icons) ? icons.CFBundleAlternateIcons : undefined
  const stringArray = (value: unknown): string[] =>
    Array.isArray(value) &&
    value.every((entry): entry is string => typeof entry === 'string')
      ? value
      : []

  return {
    applicationName,
    ...(applicationDisplayName ? { applicationDisplayName } : {}),
    ...(bundleName ? { bundleName } : {}),
    ...(dictionary.UIDesignRequiresCompatibility === true
      ? { designRequiresCompatibility: true as const }
      : {}),
    ...readStatusBarInfoPlist(infoPlist),
    sceneManifest: isRecord(dictionary.UIApplicationSceneManifest)
      ? dictionary.UIApplicationSceneManifest
      : null,
    ...(typeof dictionary.DTPlatformVersion === 'string'
      ? { dtPlatformVersion: dictionary.DTPlatformVersion }
      : {}),
    appVersion,
    buildVersion,
    bundleIdentifier,
    platform: 'ios',
    permissionUsageDescriptions,
    infoPlist,
    ...(isRecord(alternates) ? { alternateIconNames: Object.keys(alternates) } : {}),
    urlQuerySchemes: Array.isArray(dictionary.LSApplicationQueriesSchemes)
      ? dictionary.LSApplicationQueriesSchemes
      : [],
    backgroundTaskIdentifiers: stringArray(
      dictionary.BGTaskSchedulerPermittedIdentifiers,
    ),
    backgroundModes: stringArray(dictionary.UIBackgroundModes),
    supportedInterfaceOrientations: stringArray(
      dictionary.UISupportedInterfaceOrientations,
    ),
    ipadSupportedInterfaceOrientations: stringArray(
      dictionary['UISupportedInterfaceOrientations~ipad'],
    ),
    ...(() => {
      const families = parseDeviceFamilies(dictionary.UIDeviceFamily)
      return families ? { deviceFamilies: families } : {}
    })(),
  }
}

export function parseDeviceFamilies(raw: unknown): number[] | undefined {
  const parts = Array.isArray(raw) ? raw : typeof raw === 'string' ? raw.split(',') : []
  const families = new Set<number>()
  for (const part of parts) {
    const parsed =
      typeof part === 'number'
        ? part
        : typeof part === 'string' && /^\s*\d+\s*$/.test(part)
          ? Number(part.trim())
          : NaN
    if (Number.isInteger(parsed) && parsed > 0) families.add(parsed)
  }
  return families.size > 0 ? [...families].sort((a, b) => a - b) : undefined
}

export function isIpadOnlyDeviceFamilies(families?: readonly number[]): boolean {
  return Boolean(families?.length && families.includes(2) && !families.includes(1))
}

export function preferredIosDevice(
  families?: readonly number[],
): 'ipad-pro-11' | undefined {
  return isIpadOnlyDeviceFamilies(families) ? 'ipad-pro-11' : undefined
}

// one line, so the footer survives a bundle whose last statement is the Metro
// module identity footer and can be found again by reading the text.
export function createNativeAppIdentityFooter(identity: NativeAppIdentity): string {
  const footerIdentity = { ...identity }
  // native update configuration belongs to response metadata, never guest code.
  delete footerIdentity.oneUpdates
  const payload = JSON.stringify(footerIdentity)
    .replace(/\u2028/g, '\\u2028')
    .replace(/\u2029/g, '\\u2029')
    .replace(/<\//g, '<\\/')
  return `\n${NATIVE_APP_IDENTITY_PREFIX}${payload};`
}

function nativeAppIdentityFooterStart(source: string): number {
  return findBundleFooter(source, NATIVE_APP_IDENTITY_PREFIX)
}

export function readNativeAppIdentityFooter(source: string): NativeAppIdentity | null {
  const start = nativeAppIdentityFooterStart(source)
  if (start < 0) return null
  const lineEnd = source.indexOf('\n', start + 1)
  const line = source.slice(start + 1, lineEnd < 0 ? undefined : lineEnd)
  if (!line.endsWith(';')) {
    throw new Error('native app identity footer is truncated')
  }
  let parsed: unknown
  try {
    parsed = JSON.parse(line.slice(NATIVE_APP_IDENTITY_PREFIX.length, -1))
  } catch {
    throw new Error('native app identity footer is not valid JSON')
  }
  if (!isNativeAppIdentity(parsed)) {
    throw new Error('native app identity footer is malformed')
  }
  if (parsed.oneUpdates !== undefined) {
    throw new Error('native app identity footer cannot contain one updates receipt')
  }
  return parsed
}

// remove the canonical footer from a bundle builder's input, returning the
// identity it carried. the cloud artifact normalizer detaches before
// minifying — a minifier rewrites the payload (`{key:…}`, joined statements) —
// and reattaches the same canonical statement afterwards.
export function detachNativeAppIdentityFooter(source: string): {
  source: string
  identity: NativeAppIdentity | null
} {
  const start = nativeAppIdentityFooterStart(source)
  if (start < 0) return { source, identity: null }
  const identity = readNativeAppIdentityFooter(source)
  const lineEnd = source.indexOf('\n', start + 1)
  const end = lineEnd < 0 ? source.length : lineEnd
  return { source: source.slice(0, start) + source.slice(end), identity }
}

// insert the footer ahead of the Metro module identity footer when the bundle
// carries one: readers of that contract slice the bundle at its start, and the
// native identity has to stay in the text they hand to the guest. no footer
// present (a development or legacy artifact) appends.
export function insertNativeAppIdentityFooter(
  source: string,
  identity: NativeAppIdentity,
): string {
  const existing = nativeAppIdentityFooterStart(source)
  const existingEnd =
    existing < 0
      ? -1
      : source.includes('\n', existing + 1)
        ? source.indexOf('\n', existing + 1)
        : -1
  const withoutExisting =
    existing < 0
      ? source
      : source.slice(0, existing) +
        source.slice(existingEnd < 0 ? source.length : existingEnd)
  const moduleFooter = findBundleFooter(withoutExisting, METRO_MODULE_PATHS_PREFIX)
  const footer = createNativeAppIdentityFooter(identity)
  if (moduleFooter < 0) return withoutExisting + footer
  return (
    withoutExisting.slice(0, moduleFooter) + footer + withoutExisting.slice(moduleFooter)
  )
}

// ── native project extraction ────────────────────────────────────────────────

// an app without icons leaves the key out, as a stored identity does.
export function bundleIconsEntry(bundleIcons: Record<string, unknown> | undefined) {
  return bundleIcons === undefined ? {} : { bundleIcons }
}

// Info.plist and bundled service plists are native configuration, independent of Firebase initialization.
export function readGoogleSignInConfiguration(
  plist: Record<string, unknown>,
  resources: Readonly<Record<string, unknown>>,
): Record<string, unknown> {
  const clientIds: Record<string, string> = {}
  for (const [file, value] of Object.entries(resources)) {
    if (isRecord(value) && typeof value.CLIENT_ID === 'string')
      clientIds[
        file
          .split('/')
          .pop()
          ?.replace(/\.plist$/, '') ?? file
      ] = value.CLIENT_ID
  }
  const urlSchemes: string[] = []
  for (const entry of Array.isArray(plist.CFBundleURLTypes)
    ? plist.CFBundleURLTypes
    : []) {
    if (!isRecord(entry) || !Array.isArray(entry.CFBundleURLSchemes)) continue
    for (const scheme of entry.CFBundleURLSchemes)
      if (typeof scheme === 'string') urlSchemes.push(scheme)
  }
  const optional = {
    clientId: plist.GIDClientID,
    serverClientId: plist.GIDServerClientID,
    hostedDomain: plist.GIDHostedDomain,
    openIDRealm: plist.GIDOpenIDRealm,
  }
  return {
    ...Object.fromEntries(
      Object.entries(optional).filter(([, value]) => value !== undefined),
    ),
    urlSchemes,
    clientIds,
  }
}

function plistString(plist: string, key: string): string | null {
  const match = plist.match(new RegExp(`<key>${key}</key>\\s*<string>([^<]*)</string>`))
  return match ? match[1].trim() : null
}

// a nested plist value with each string's build settings expanded where
// they resolve, as Xcode processes the Info.plist.
function resolvePlistStrings(
  value: Record<string, unknown>,
  settings: Record<string, string>,
): Record<string, unknown> {
  const resolve = (item: unknown): unknown =>
    typeof item === 'string'
      ? (resolveBuildSetting(item, settings) ?? item)
      : Array.isArray(item)
        ? item.map(resolve)
        : isRecord(item)
          ? resolvePlistStrings(item, settings)
          : item
  return Object.fromEntries(
    Object.entries(value).map(([key, item]) => [key, resolve(item)]),
  )
}

export type InfoPlistValue =
  | string
  | number
  | boolean
  | readonly InfoPlistValue[]
  | { readonly [key: string]: InfoPlistValue }

function isInfoPlistValue(value: unknown): value is InfoPlistValue {
  if (typeof value === 'string' || typeof value === 'boolean') return true
  if (typeof value === 'number') return Number.isFinite(value)
  if (Array.isArray(value)) return value.every(isInfoPlistValue)
  return isRecord(value) && Object.values(value).every(isInfoPlistValue)
}

// an Info.plist's entries as Bundle.main.infoDictionary holds them. a string
// whose build settings do not resolve, and dates and data, which the identity
// cannot carry, stay absent.
export function readInfoPlistValues(
  dictionary: Record<string, unknown>,
  resolve: (value: string) => string | null,
): Record<string, InfoPlistValue> {
  const read = (value: unknown): InfoPlistValue | undefined => {
    if (typeof value === 'string') return resolve(value) ?? undefined
    if (typeof value === 'boolean') return value
    if (typeof value === 'number') return Number.isFinite(value) ? value : undefined
    if (Array.isArray(value))
      return value.flatMap((entry) => {
        const item = read(entry)
        return item === undefined ? [] : [item]
      })
    if (!isRecord(value) || value instanceof Date || ArrayBuffer.isView(value))
      return undefined
    return entries(value)
  }
  const entries = (value: Record<string, unknown>) => {
    const result: Record<string, InfoPlistValue> = {}
    for (const [key, entry] of Object.entries(value)) {
      const item = read(entry)
      if (item !== undefined) result[key] = item
    }
    return result
  }
  return entries(dictionary)
}

// Xcode build settings support `$(VAR)` references, so a plist value can only
// be read against the settings of the configuration the binary ships with.
// references recurse because a setting may itself reference another, and a
// value whose reference cannot be fully resolved — an unknown variable or a
// modifier this reader does not implement — is rejected rather than asserted.
function resolveBuildSetting(
  value: string,
  settings: Record<string, string>,
  depth = 0,
): string | null {
  if (depth > 8) return null
  let unresolved = false
  const resolved = value.replace(/\$\(([^()]+)\)/g, (_match, reference: string) => {
    const separator = reference.indexOf(':')
    if (separator >= 0) {
      unresolved = true
      return ''
    }
    const replacement = settings[reference]
    if (replacement === undefined) {
      unresolved = true
      return ''
    }
    return replacement
  })
  if (unresolved) return null
  if (resolved.includes('$(')) return resolveBuildSetting(resolved, settings, depth + 1)
  return resolved
}

// an identity field is only usable when it is a real value: non-empty and free
// of any unresolved build-setting syntax.
function resolvedIdentityField(value: string | null): string | null {
  const trimmed = value?.trim() ?? ''
  if (!trimmed || trimmed.includes('$(')) return null
  return trimmed
}

function identityFieldFrom(
  settings: Record<string, string>,
  raw: string | null,
  fallbackSetting: string | undefined,
): string | null {
  if (raw !== null) return resolvedIdentityField(resolveBuildSetting(raw, settings))
  return resolvedIdentityField(nonEmptyString(fallbackSetting ?? null))
}

function readBuildSettingsBlock(source: string, start: number): string {
  // start is the index of `{`; walk to its matching close so nested arrays and
  // dictionaries inside buildSettings stay part of the block.
  let depth = 0
  for (let index = start; index < source.length; index++) {
    const character = source[index]
    if (character === '{') depth++
    else if (character === '}') {
      depth--
      if (depth === 0) return source.slice(start, index + 1)
    }
  }
  return source.slice(start)
}

function parseBuildSettings(block: string): Record<string, string> {
  const settings: Record<string, string> = {}
  const matchPattern = /([A-Za-z0-9_]+) = ("(?:[^"\\]|\\.)*"|[^;{}]*);/g
  let match: RegExpExecArray | null
  while ((match = matchPattern.exec(block)) !== null) {
    const raw = match[2].trim()
    settings[match[1]] = raw.startsWith('"') ? raw.slice(1, -1) : raw.trim()
  }
  return settings
}

// the Release XCBuildConfiguration of the app target: the configuration whose
// INFOPLIST_FILE is the plist being resolved, else the one whose PRODUCT_NAME
// names the target directory. Debug settings (suffixes, dev bundle ids) must
// never win.
function appTargetReleaseSettings(
  pbxproj: string,
  targetName: string,
  infoPlistRelativePath: string,
): Record<string, string> | null {
  const configurationPattern = /\/\* (Release|Debug) \*\/ = \{/g
  const candidates: Array<{ name: string; settings: Record<string, string> }> = []
  let match: RegExpExecArray | null
  while ((match = configurationPattern.exec(pbxproj)) !== null) {
    const blockStart = pbxproj.indexOf('{', match.index)
    if (blockStart < 0) continue
    const block = readBuildSettingsBlock(pbxproj, blockStart)
    const buildSettingsStart = block.indexOf('buildSettings = {')
    if (buildSettingsStart < 0) continue
    const settings = parseBuildSettings(
      readBuildSettingsBlock(block, block.indexOf('{', buildSettingsStart)),
    )
    candidates.push({ name: match[1], settings })
  }
  const plistMatch = (settings: Record<string, string>): boolean => {
    const plist = settings.INFOPLIST_FILE
    if (!plist) return false
    const normalized = plist.replace(/^"|"$/g, '')
    return (
      normalized === infoPlistRelativePath ||
      infoPlistRelativePath.endsWith(`/${normalized}`) ||
      normalized.endsWith(`/${infoPlistRelativePath}`)
    )
  }
  const named = (settings: Record<string, string>): boolean =>
    resolveBuildSetting(settings.PRODUCT_NAME ?? '', settings) === targetName
  return (
    candidates.find(
      (candidate) => candidate.name === 'Release' && plistMatch(candidate.settings),
    )?.settings ??
    candidates.find(
      (candidate) => candidate.name === 'Release' && named(candidate.settings),
    )?.settings ??
    null
  )
}

// an app target's delegate lives in the folder named for the target.
const APP_DELEGATE_PATH_RE = /(?:^|\/)(?:ios\/)?([^/]+)\/AppDelegate\.(?:swift|mm|m)$/

function nativeAppIdentityFromIos(
  files: NativeAppIdentityFiles,
  parseInfoPlist: (source: string) => unknown,
  iosTarget?: string,
  resourceUri?: (file: string) => string | undefined,
): NativeAppIdentity | null {
  const pbxprojPath =
    Object.keys(files).find((path) =>
      /(?:^|\/)ios\/[^/]+\.xcodeproj\/project\.pbxproj$/.test(path),
    ) ??
    Object.keys(files).find((path) =>
      /(?:^|\/)[^/]+\.xcodeproj\/project\.pbxproj$/.test(path),
    ) ??
    Object.keys(files).find((path) => /(?:^|\/)project\.pbxproj$/.test(path))
  if (!pbxprojPath) return null
  const pbxproj = files[pbxprojPath]

  let objects: PlistDict = {}
  try {
    const parsed = parseOpenStepPlist(pbxproj)
    if (isRecord(parsed)) {
      objects = isRecord(parsed.objects) ? parsed.objects : parsed
    }
  } catch {
    // fallback if unparseable
  }

  interface NativeTargetSummary {
    id: string
    name: string
    productType?: string
    buildConfigurationList?: string
  }
  const targets: NativeTargetSummary[] = []
  for (const [id, obj] of Object.entries(objects)) {
    if (isRecord(obj) && obj.isa === 'PBXNativeTarget' && typeof obj.name === 'string') {
      targets.push({
        id,
        name: obj.name,
        productType: typeof obj.productType === 'string' ? obj.productType : undefined,
        buildConfigurationList:
          typeof obj.buildConfigurationList === 'string'
            ? obj.buildConfigurationList
            : undefined,
      })
    }
  }
  const applicationTargetNames = new Set(
    targets
      .filter(
        (t) =>
          t.productType === 'com.apple.product-type.application' ||
          (t.name === iosTarget && t.productType === XCODE_APP_CLIP_PRODUCT_TYPE),
      )
      .map((t) => t.name),
  )
  if (applicationTargetNames.size === 0) {
    for (const match of pbxproj.matchAll(
      /isa = PBXNativeTarget;[^}]*?name = "?([^";]+)"?;[^}]*?productType = "com\.apple\.product-type\.application";/g,
    )) {
      applicationTargetNames.add(match[1])
    }
  }

  let targetName: string | null = null
  if (iosTarget) {
    if (applicationTargetNames.has(iosTarget)) {
      targetName = iosTarget
    } else {
      return null
    }
  } else if (applicationTargetNames.size === 1) {
    targetName = [...applicationTargetNames][0]!
  } else if (applicationTargetNames.size > 1) {
    const delegateTargets = Object.keys(files)
      .filter((path) => !path.includes('/Pods/'))
      .map((path) => path.match(APP_DELEGATE_PATH_RE)?.[1])
      .filter(
        (name): name is string =>
          typeof name === 'string' && applicationTargetNames.has(name),
      )
    if (delegateTargets.length === 1) {
      targetName = delegateTargets[0]!
    } else {
      return null
    }
  } else {
    return null
  }

  const selectedTarget = targets.find((t) => t.name === targetName)
  const settings: Record<string, string> = {
    TARGET_NAME: targetName,
    PRODUCT_NAME: targetName,
  }
  for (const obj of Object.values(objects)) {
    if (
      isRecord(obj) &&
      obj.isa === 'PBXProject' &&
      typeof obj.buildConfigurationList === 'string'
    ) {
      const listObj = objects[obj.buildConfigurationList]
      if (isRecord(listObj) && Array.isArray(listObj.buildConfigurations)) {
        for (const configId of listObj.buildConfigurations) {
          if (typeof configId === 'string') {
            const configObj = objects[configId]
            if (
              isRecord(configObj) &&
              configObj.name === 'Release' &&
              isRecord(configObj.buildSettings)
            ) {
              for (const [k, v] of Object.entries(configObj.buildSettings)) {
                if (typeof v === 'string') settings[k] = v
              }
            }
          }
        }
      }
    }
  }
  if (selectedTarget?.buildConfigurationList) {
    const listObj = objects[selectedTarget.buildConfigurationList]
    if (isRecord(listObj) && Array.isArray(listObj.buildConfigurations)) {
      for (const configId of listObj.buildConfigurations) {
        if (typeof configId === 'string') {
          const configObj = objects[configId]
          if (
            isRecord(configObj) &&
            configObj.name === 'Release' &&
            isRecord(configObj.buildSettings)
          ) {
            for (const [k, v] of Object.entries(configObj.buildSettings)) {
              if (typeof v === 'string') settings[k] = v
            }
          }
        }
      }
    }
  } else {
    const legacy = appTargetReleaseSettings(
      pbxproj,
      targetName,
      `${targetName}/Info.plist`,
    )
    if (legacy) Object.assign(settings, legacy)
  }

  let plist: string | undefined
  const infoPlistPath = settings.INFOPLIST_FILE
  if (infoPlistPath) {
    const normalized = infoPlistPath.replace(/^"|"$/g, '')
    plist =
      files[`ios/${normalized}`] ??
      files[normalized] ??
      Object.entries(files).find(([k]) => k.endsWith(`/${normalized}`))?.[1]
  }
  if (!plist) {
    plist =
      files[`ios/${targetName}/Info.plist`] ??
      files[`${targetName}/Info.plist`] ??
      Object.entries(files).find(([k]) => k.endsWith(`/${targetName}/Info.plist`))?.[1]
  }
  if (!plist) return null

  const bundleIdentifier = identityFieldFrom(
    settings,
    plistString(plist, 'CFBundleIdentifier'),
    settings.PRODUCT_BUNDLE_IDENTIFIER,
  )
  if (!bundleIdentifier) return null

  const appVersion = identityFieldFrom(
    settings,
    plistString(plist, 'CFBundleShortVersionString'),
    settings.MARKETING_VERSION,
  )
  const buildVersion = identityFieldFrom(
    settings,
    plistString(plist, 'CFBundleVersion'),
    settings.CURRENT_PROJECT_VERSION,
  )

  // CFNetwork names the bundle by CFBundleName, else the executable, which
  // Xcode names after PRODUCT_NAME.
  const bundleName =
    identityFieldFrom(
      settings,
      plistString(plist, 'CFBundleName'),
      settings.PRODUCT_NAME,
    ) ??
    resolvedIdentityField(resolveBuildSetting(settings.PRODUCT_NAME ?? '', settings)) ??
    resolvedIdentityField(targetName)
  if (!bundleName) return null
  const applicationName =
    identityFieldFrom(settings, plistString(plist, 'CFBundleDisplayName'), undefined) ??
    bundleName

  // native purpose strings and URL query declarations travel here. parse XML
  // with the build-side parser; the browser transport has no XML dependency.
  const dictionary = parseInfoPlist(plist)
  if (!isRecord(dictionary)) throw new Error('native app Info.plist is not a dictionary')
  const signs = settings.CODE_SIGNING_ALLOWED !== 'NO'
  let signing: ReturnType<typeof readSigningEntitlements> = {
    siriEntitled: false,
    healthKitEntitled: false,
    pushEntitled: false,
    ...(signs && NO_APPLICATION_GROUPS),
  }
  if (signs && settings.CODE_SIGN_ENTITLEMENTS) {
    const entitlementPath = resolveBuildSetting(settings.CODE_SIGN_ENTITLEMENTS, settings)
    if (!entitlementPath)
      throw new Error('CODE_SIGN_ENTITLEMENTS has unresolved build settings')
    const source = files[`ios/${entitlementPath}`] ?? files[entitlementPath]
    if (source === undefined)
      throw new Error(`missing selected entitlement input ${entitlementPath}`)
    const entitlements = parseInfoPlist(source)
    const team = resolveBuildSetting(settings.DEVELOPMENT_TEAM ?? '', settings) ?? ''
    const packaging = {
      ...settings,
      AppIdentifierPrefix: simulatorAppIdentifierPrefix(team),
      TeamIdentifierPrefix: team ? `${team}.` : '',
      CFBundleIdentifier: bundleIdentifier,
    }
    signing = {
      ...NO_APPLICATION_GROUPS,
      ...readSigningEntitlements(entitlements, (value) =>
        resolveBuildSetting(value, packaging),
      ),
    }
  }

  const declaredDisplayName = dictionary.CFBundleDisplayName
  const applicationDisplayName =
    typeof declaredDisplayName === 'string'
      ? resolveBuildSetting(declaredDisplayName, settings)
      : undefined
  if (applicationDisplayName === null)
    throw new Error('native app Info.plist CFBundleDisplayName is unresolved')
  const declaredBackgroundColor = dictionary.RCTRootViewBackgroundColor
  const rootViewBackgroundColor =
    typeof declaredBackgroundColor === 'number' &&
    Number.isInteger(declaredBackgroundColor)
      ? declaredBackgroundColor
      : undefined
  const designRequiresCompatibility = dictionary.UIDesignRequiresCompatibility === true
  const declaredPlatformVersion = dictionary.DTPlatformVersion
  const dtPlatformVersion =
    typeof declaredPlatformVersion === 'string'
      ? resolveBuildSetting(declaredPlatformVersion, settings)
      : undefined
  if (dtPlatformVersion === null)
    throw new Error('native app Info.plist DTPlatformVersion is unresolved')
  const icons = dictionary.CFBundleIcons
  const alternates = isRecord(icons) ? icons.CFBundleAlternateIcons : undefined
  const alternateIconNames = new Set<string>()
  for (const name of isRecord(alternates) ? Object.keys(alternates) : []) {
    const resolved = resolveBuildSetting(name, settings)
    if (resolved === null) throw new Error('native alternate icon name is unresolved')
    alternateIconNames.add(resolved)
  }
  // xcode writes the declared asset catalog names into the compiled plist.
  const alternateSetting = resolveBuildSetting(
    settings.ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES ?? '',
    settings,
  )
  if (alternateSetting === null)
    throw new Error('native alternate icon setting is unresolved')
  const catalogAlternateNames: string[] = []
  for (const match of alternateSetting
    .replace(/\\"/g, '"')
    .matchAll(/"([^"]*)"|([^\s(),]+)/g)) {
    const name = match[1] ?? match[2]
    alternateIconNames.add(name)
    catalogAlternateNames.push(name)
  }
  // swift casts the whole configured value to [String]; a mixed array grants none.
  const intentIds = dictionary.OneAppIntentIdentifiers
  const appIntentIdentifiers =
    Array.isArray(intentIds) && intentIds.every((value) => typeof value === 'string')
      ? intentIds.map((value: string) => resolveBuildSetting(value, settings))
      : []
  const backgroundIds = dictionary.BGTaskSchedulerPermittedIdentifiers
  const backgroundTaskIdentifiers =
    Array.isArray(backgroundIds) &&
    backgroundIds.every((value) => typeof value === 'string')
      ? backgroundIds.map((value: string) => resolveBuildSetting(value, settings))
      : []
  const declaredModes = dictionary.UIBackgroundModes
  const backgroundModes =
    Array.isArray(declaredModes) &&
    declaredModes.every((value) => typeof value === 'string')
      ? declaredModes.map((value: string) => resolveBuildSetting(value, settings))
      : []
  // the root orientation controller casts each plist list as a whole [String].
  const screenOrientationLists = [
    'UISupportedInterfaceOrientations',
    'UISupportedInterfaceOrientations~ipad',
  ].map((key) => {
    const list = dictionary[key]
    if (!Array.isArray(list) || !list.every((value) => typeof value === 'string'))
      return []
    return list.map((value: string) => {
      const resolved = resolveBuildSetting(value, settings)
      if (resolved === null) throw new Error(`native app Info.plist ${key} is unresolved`)
      return resolved
    })
  })
  const [supportedInterfaceOrientations, ipadSupportedInterfaceOrientations] =
    screenOrientationLists
  const declaredDefaultOrientationMask = dictionary.EXDefaultScreenOrientationMask
  const defaultScreenOrientationMask =
    typeof declaredDefaultOrientationMask === 'string'
      ? resolveBuildSetting(declaredDefaultOrientationMask, settings)
      : undefined
  if (defaultScreenOrientationMask === null)
    throw new Error('native app Info.plist EXDefaultScreenOrientationMask is unresolved')
  const declaredShareGroup = dictionary.ExpoShareIntoAppGroupId
  const shareIntoAppGroupId =
    typeof declaredShareGroup === 'string'
      ? resolveBuildSetting(declaredShareGroup, settings)
      : undefined
  if (shareIntoAppGroupId === null)
    throw new Error('native app Info.plist ExpoShareIntoAppGroupId is unresolved')
  const declaredRtcGroup = dictionary.RTCAppGroupIdentifier
  const rtcAppGroupIdentifier =
    typeof declaredRtcGroup === 'string'
      ? resolveBuildSetting(declaredRtcGroup, settings)
      : undefined
  if (rtcAppGroupIdentifier === null)
    throw new Error('native app Info.plist RTCAppGroupIdentifier is unresolved')
  const declaredScreenShareExtension = dictionary.ScreenShareExtensionBundleId
  const screenShareExtensionBundleId =
    typeof declaredScreenShareExtension === 'string'
      ? resolveBuildSetting(declaredScreenShareExtension, settings)
      : undefined
  if (screenShareExtensionBundleId === null)
    throw new Error('native app Info.plist ScreenShareExtensionBundleId is unresolved')
  const querySchemes = dictionary.LSApplicationQueriesSchemes
  if (querySchemes !== undefined && !Array.isArray(querySchemes)) {
    throw new Error('native app Info.plist LSApplicationQueriesSchemes is not an array')
  }
  const urlQuerySchemes = (querySchemes ?? []).map((value: unknown) => {
    if (typeof value !== 'string') return value
    const resolved = resolveBuildSetting(value, settings)
    if (resolved === null)
      throw new Error('native app Info.plist LSApplicationQueriesSchemes is unresolved')
    return resolved
  })
  const permissionUsageDescriptions: Record<string, unknown> = {}
  for (const [key, value] of Object.entries(dictionary)) {
    if (
      !/^NS.*UsageDescription$/.test(key) &&
      key !== 'NSLocationTemporaryUsageDescriptionDictionary'
    )
      continue
    // retain non-string plist values: the native factory checks key presence.
    if (typeof value !== 'string') {
      permissionUsageDescriptions[key] = value
      continue
    }
    const resolved = resolveBuildSetting(value, settings)
    if (resolved === null) throw new Error(`native app Info.plist ${key} is unresolved`)
    permissionUsageDescriptions[key] = resolved
  }

  const infoPlist = readInfoPlistValues(dictionary, (value) =>
    resolveBuildSetting(value, settings),
  )

  // Xcode's generated Info.plist uses these build settings only when enabled.
  // source: developer.apple.com/documentation/xcode/build-settings-reference.
  if (settings.GENERATE_INFOPLIST_FILE === 'YES') {
    for (const [setting, value] of Object.entries(settings)) {
      if (!/^INFOPLIST_KEY_NS.*UsageDescription$/.test(setting)) continue
      const key = setting.slice('INFOPLIST_KEY_'.length)
      const resolved = resolveBuildSetting(value, settings)
      if (resolved === null)
        throw new Error(`native app build setting ${setting} is unresolved`)
      permissionUsageDescriptions[key] = resolved
    }
  }

  const includeAllAppIcons =
    resolveBuildSetting(
      settings.ASSETCATALOG_COMPILER_INCLUDE_ALL_APPICON_ASSETS ?? '',
      settings,
    ) === 'YES'
  const resources = new Set<string>()
  if (resourceUri || includeAllAppIcons) {
    if (!selectedTarget)
      throw new Error('native app icon target membership is unresolved')
    const join = (base: string, own: string): string => {
      const segments: string[] = []
      for (const segment of `${base}/${own}`.split('/')) {
        if (segment === '' || segment === '.') continue
        if (segment === '..' && segments.length > 0 && segments.at(-1) !== '..')
          segments.pop()
        else segments.push(segment)
      }
      return `${base.startsWith('/') ? '/' : ''}${segments.join('/')}`
    }
    const project = Object.values(objects).find(
      (object) => isRecord(object) && object.isa === 'PBXProject',
    )
    const projectDir = join(
      pbxprojPath.replace(/(?:^|\/)[^/]+\.xcodeproj\/project\.pbxproj$/, ''),
      isRecord(project) && typeof project.projectDirPath === 'string'
        ? project.projectDirPath
        : '',
    )
    const paths = Object.keys(files)
    xcodeTargetMemberVisitor(objects)(
      selectedTarget.id,
      xcodePathResolver(objects, projectDir, join),
      (file) => {
        if (Object.hasOwn(files, file)) return [file]
        const prefix = file === '' ? '' : `${file.replace(/\/$/, '')}/`
        return paths.filter(
          (path) =>
            path.startsWith(prefix) && !/(?:^|\/)\./.test(path.slice(prefix.length)),
        )
      },
      join,
      (file, kind) => {
        if (kind === 'resource') resources.add(file)
      },
    )
  }
  const primaryAppIconName =
    resolveBuildSetting(settings.ASSETCATALOG_COMPILER_APPICON_NAME ?? '', settings) ?? ''
  if (includeAllAppIcons) {
    for (const name of includeAllAppIconNames([...resources], primaryAppIconName)) {
      if (!alternateIconNames.has(name)) {
        alternateIconNames.add(name)
        catalogAlternateNames.push(name)
      }
    }
  }

  const rootModuleName = readRootModuleName(
    Object.entries(files)
      .filter(
        ([path]) =>
          !path.includes('/Pods/') &&
          (/(?:^|\/)(?:ios\/)?AppDelegate\.(?:swift|mm|m)$/.test(path) ||
            path.match(APP_DELEGATE_PATH_RE)?.[1] === targetName),
      )
      .map(([, source]) => source),
  )

  return {
    applicationName,
    ...(applicationDisplayName === undefined ? {} : { applicationDisplayName }),
    ...(rootModuleName === undefined ? {} : { rootModuleName }),
    ...(rootViewBackgroundColor === undefined ? {} : { rootViewBackgroundColor }),
    ...(designRequiresCompatibility ? { designRequiresCompatibility } : {}),
    ...readStatusBarInfoPlist(infoPlist),
    sceneManifest: isRecord(dictionary.UIApplicationSceneManifest)
      ? resolvePlistStrings(dictionary.UIApplicationSceneManifest, settings)
      : null,
    ...(dtPlatformVersion === undefined ? {} : { dtPlatformVersion }),
    bundleName,
    appVersion,
    buildVersion,
    bundleIdentifier,
    platform: 'ios',
    googleSignIn: readGoogleSignInConfiguration(
      dictionary,
      Object.fromEntries(
        [...resources]
          .filter((file) => file.endsWith('.plist') && files[file])
          .map((file) => [file, parseInfoPlist(files[file])]),
      ),
    ),
    supportedInterfaceOrientations,
    ipadSupportedInterfaceOrientations,
    ...(() => {
      const families =
        parseDeviceFamilies(dictionary.UIDeviceFamily) ??
        parseDeviceFamilies(settings.TARGETED_DEVICE_FAMILY)
      return families ? { deviceFamilies: families } : {}
    })(),
    ...(defaultScreenOrientationMask === undefined
      ? {}
      : { defaultScreenOrientationMask }),
    alternateIconNames: [...alternateIconNames],
    ...bundleIconsEntry(
      resolveNativeBundleIcons(icons, catalogAlternateNames, (value) => {
        const resolved = resolveBuildSetting(value, settings)
        if (resolved === null)
          throw new Error('native bundle icon reference is unresolved')
        return resolved
      }),
    ),
    ...(resourceUri
      ? {
          appIconArtwork: resolveNativeAppIconArtwork(
            [...resources],
            (file) => files[file] ?? null,
            resourceUri,
            icons,
            primaryAppIconName,
            [...alternateIconNames],
            (value) => {
              const resolved = resolveBuildSetting(value, settings)
              if (resolved === null)
                throw new Error('native app icon reference is unresolved')
              return resolved
            },
            legacyPlistIconFiles(dictionary, (value) => {
              const resolved = resolveBuildSetting(value, settings)
              if (resolved === null)
                throw new Error('native app icon reference is unresolved')
              return resolved
            }),
          ),
        }
      : {}),
    permissionUsageDescriptions,
    infoPlist,
    urlQuerySchemes,
    ...signing,
    ...(shareIntoAppGroupId === undefined ? {} : { shareIntoAppGroupId }),
    ...(rtcAppGroupIdentifier === undefined ? {} : { rtcAppGroupIdentifier }),
    ...(screenShareExtensionBundleId === undefined
      ? {}
      : { screenShareExtensionBundleId }),
    backgroundTaskIdentifiers: backgroundTaskIdentifiers.every((value) => value !== null)
      ? backgroundTaskIdentifiers
      : [],
    backgroundModes: backgroundModes.every((value) => value !== null)
      ? backgroundModes
      : [],
    appIntentIdentifiers: appIntentIdentifiers.every((value) => value !== null)
      ? appIntentIdentifiers
      : [],
  }
}

// the module an app's own sources start react native with: the template
// `startReactNative(withModuleName: "X")`, RCTAppDelegate's
// `self.moduleName = @"X"` and RCTRootView's `moduleName:@"X"`. a target that
// names several (an app launching a different root per scene) names none.
const ROOT_MODULE_NAME_RE = /(?:\bm|M)oduleName\s*[:=]\s*@?"([^"\\]+)"/g

export function readRootModuleName(sources: readonly string[]): string | undefined {
  const names = new Set<string>()
  for (const source of sources) {
    for (const match of source.matchAll(ROOT_MODULE_NAME_RE)) names.add(match[1]!)
  }
  return names.size === 1 ? [...names][0] : undefined
}

export function canExtractNativeAppIdentity(
  platform: unknown,
): platform is NativeAppIdentityPlatform {
  return platform === 'ios' || platform === 'android'
}

// the bundle platform's identity reader. selecting it here keeps every native
// project reader free of platform branches.
export function selectNativeAppIdentityReader<Reader>(
  platform: unknown,
  readers: Readonly<Record<NativeAppIdentityPlatform, Reader>>,
): Reader | null {
  return canExtractNativeAppIdentity(platform) ? readers[platform] : null
}

// read the identity a bundle builder transports. files are project-relative
// paths to their text, so both a checked-out app directory and a stored
// project file map resolve identically. null when the project carries no
// resolvable native config.
export function extractNativeAppIdentityFromFiles(
  files: NativeAppIdentityFiles,
  platform: unknown,
  parseInfoPlist: (source: string) => unknown,
  iosTarget?: string,
  resourceUri?: (file: string) => string | undefined,
  androidMergedManifest?: string,
): NativeAppIdentity | null {
  if (platform === 'android') {
    const candidates = androidMergedManifest
      ? [androidMergedManifest]
      : Object.keys(files).filter((file) =>
          /^android\/[^/]+\/build\/intermediates\/merged_manifests\/.+\/AndroidManifest\.xml$/.test(
            file,
          ),
        )
    if (candidates.length !== 1) return null
    const source = files[candidates[0]!]
    return source === undefined
      ? null
      : nativeAppIdentityFromAndroidManifest(source, candidates[0]!, files)
  }
  return platform === 'ios'
    ? nativeAppIdentityFromIos(files, parseInfoPlist, iosTarget, resourceUri)
    : null
}
