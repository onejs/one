import { compileAndroidStringValue } from './android-string-value'
import { parseXml, type XmlElement } from './android-xml'
import type {
  AndroidManifestPermission,
  AndroidPackageManifest,
} from './androidGradleContract'
import type { NativeAppIdentity } from './native-app-identity'

function manifestAttributes(manifest: XmlElement) {
  const androidPrefix = Object.entries(manifest.attributes)
    .find(
      ([name, value]) =>
        name.startsWith('xmlns:') &&
        value === 'http://schemas.android.com/apk/res/android',
    )?.[0]
    .slice('xmlns:'.length)
  const attribute = `${androidPrefix ?? 'android'}:`
  const application = manifest.children.find((child) => child.name === 'application')
  let complete = !!androidPrefix
  // an unconsumed merger marker or placeholder is not a completed app output.
  const toolsPrefixes = Object.entries(manifest.attributes)
    .filter(
      ([name, value]) =>
        name.startsWith('xmlns:') && value === 'http://schemas.android.com/tools',
    )
    .map(([name]) => `${name.slice('xmlns:'.length)}:`)
  const androidManifestPermissions: AndroidManifestPermission[] = []
  for (const element of manifest.children) {
    if (
      !['uses-permission', 'uses-permission-sdk-23', 'uses-permission-sdk-m'].includes(
        element.name,
      )
    )
      continue
    const name = element.attributes[`${attribute}name`]
    const max = element.attributes[`${attribute}maxSdkVersion`]
    // feature-dependent declarations need the installed device's feature set.
    // resource references and unresolved placeholders cannot certify a permission.
    if (
      !name ||
      Object.keys(element.attributes).some((key) =>
        toolsPrefixes.some((prefix) => key.startsWith(prefix)),
      ) ||
      /\$\{|^[@?]/.test(name) ||
      element.attributes[`${attribute}requiredFeature`] !== undefined ||
      element.attributes[`${attribute}requiredNotFeature`] !== undefined ||
      (max !== undefined && !/^\d+$/.test(max))
    ) {
      complete = false
      continue
    }
    androidManifestPermissions.push({
      name,
      minSdkVersion: element.name === 'uses-permission' ? 1 : 23,
      ...(max === undefined ? {} : { maxSdkVersion: Number(max) }),
    })
  }
  return { attribute, application, androidManifestPermissions, complete }
}

export function androidPackageManifest(
  manifest: XmlElement | undefined,
): AndroidPackageManifest {
  if (!manifest)
    return {
      applicationLabel: null,
      versionName: null,
      supportsRtl: false,
      requestedPermissions: [],
    }
  const { attribute, application, androidManifestPermissions } =
    manifestAttributes(manifest)
  const rtl = application?.attributes[`${attribute}supportsRtl`]
  return {
    versionName: manifest.attributes[attribute + 'versionName'] ?? null,
    applicationLabel: application?.attributes[attribute + 'label'] ?? null,
    supportsRtl: /^(?:true|True|TRUE)$/.test(rtl?.trim() ?? ''),
    requestedPermissions: androidManifestPermissions,
  }
}

// only a completed manifest merger output can certify a native app identity.
export function nativeAppIdentityFromAndroidManifest(
  source: string,
  file: string,
  files: Readonly<Record<string, string>> = {},
): NativeAppIdentity | null {
  const document = parseXml(source, file)
  if (document.children.length !== 1) return null
  const manifest = document.children[0]!
  if (manifest.name !== 'manifest') return null
  const { attribute, application, androidManifestPermissions, complete } =
    manifestAttributes(manifest)
  const bundleIdentifier = manifest.attributes.package
  const appVersion = manifest.attributes[`${attribute}versionName`]
  const buildVersion = manifest.attributes[`${attribute}versionCode`]
  if (
    !complete ||
    !application ||
    !bundleIdentifier ||
    !appVersion ||
    !buildVersion ||
    !/^[1-9][0-9]*$/.test(buildVersion) ||
    [bundleIdentifier, appVersion].some((value) => /\$\{|^[@?]/.test(value))
  )
    return null

  // one prebuild writes native.app.photoLibrary.addOnly as application meta-data
  // once the merger has combined the app and linked libraries. resource
  // references, placeholders and false stay uncertified like the Kotlin
  // PackageManager read's default.
  let androidPhotoLibraryAddOnly: true | undefined
  for (const element of application.children) {
    if (
      element.name !== 'meta-data' ||
      element.attributes[`${attribute}name`] !== 'one.photoLibrary.addOnly'
    )
      continue
    // aapt2 parses true, True and TRUE as the boolean true
    if (
      /^(?:true|True|TRUE)$/.test(element.attributes[`${attribute}value`]?.trim() ?? '')
    )
      androidPhotoLibraryAddOnly = true
  }
  let label = application.attributes[`${attribute}label`]
  let applicationName: string | null = null
  if (label && !/\$\{|^[@?]/.test(label)) applicationName = label
  else if (label?.startsWith('@string/')) {
    const resourceDirectory = androidMergedResourceValuesDirectory(file)
    const resourceFile = resourceDirectory
      ? `${resourceDirectory}/values/values.xml`
      : null
    const resources = resourceFile ? files[resourceFile] : undefined
    if (resources !== undefined && resourceFile) {
      const document = parseXml(resources, resourceFile)
      const root = document.children[0]
      if (document.children.length === 1 && root?.name === 'resources') {
        const qualified = Object.entries(files)
          .filter(
            ([name]) =>
              name.startsWith(`${resourceDirectory}/values-`) && name.endsWith('.xml'),
          )
          .flatMap(([name, source]) => parseXml(source, name).children)
          .flatMap((root) => root.children)
        const visited = new Set<string>()
        while (label?.startsWith('@string/') && !visited.has(label)) {
          visited.add(label)
          const name = label.slice('@string/'.length)
          // no device resource configuration travels with this build metadata.
          // a qualified override makes a default label insufficient evidence.
          if (
            qualified.some(
              (element) =>
                (element.name === 'string' ||
                  (element.name === 'item' && element.attributes.type === 'string')) &&
                element.attributes.name === name,
            )
          )
            break
          const matches = root.children.filter(
            (element) =>
              (element.name === 'string' ||
                (element.name === 'item' && element.attributes.type === 'string')) &&
              element.attributes.name === name,
          )
          const value = matches.length === 1 ? matches[0] : undefined
          // styled or unresolved values cannot certify a plain application label.
          if (!value || value.children.length) break
          label = value.text.trim()
          if (/^[@?]/.test(label)) continue
          applicationName = compileAndroidStringValue(value.text, resourceFile) || null
          break
        }
      }
    }
  }
  const targetSdk = manifest.children
    .find((element) => element.name === 'uses-sdk')
    ?.attributes[`${attribute}targetSdkVersion`]?.trim()
  // PackageParser permits cleartext by default below API 28
  const cleartext =
    application.attributes[`${attribute}usesCleartextTraffic`]?.trim() ?? ''
  const usesCleartextTraffic = /^(?:true|True|TRUE)$/.test(cleartext)
    ? true
    : !/^(?:false|False|FALSE)$/.test(cleartext) &&
      !(targetSdk && /^[1-9][0-9]*$/.test(targetSdk) && Number(targetSdk) >= 28)
  return {
    applicationName,
    appVersion,
    buildVersion,
    bundleIdentifier,
    platform: 'android',
    androidManifestPermissions,
    ...(targetSdk && /^[1-9][0-9]*$/.test(targetSdk)
      ? { androidTargetSdk: Number(targetSdk) }
      : {}),
    // aapt2 parses true, True and TRUE as the boolean true
    ...(/^(?:true|True|TRUE)$/.test(
      application.attributes[`${attribute}supportsRtl`]?.trim() ?? '',
    )
      ? { androidSupportsRtl: true as const }
      : {}),
    ...(usesCleartextTraffic ? { androidUsesCleartextTraffic: true as const } : {}),
    ...(androidPhotoLibraryAddOnly === undefined ? {} : { androidPhotoLibraryAddOnly }),
  }
}

// AGP's resource merger writes the selected variant's uncompiled values here.
// raw src/main resources cannot certify flavor, build type or library overrides.
export function androidMergedResourceValuesDirectory(
  manifestFile: string,
): string | null {
  const match =
    /^(.*\/build\/intermediates\/)merged_manifests\/([^/]+)\/[^/]+\/AndroidManifest\.xml$/.exec(
      manifestFile,
    )
  if (!match) return null
  const [, intermediates, variant] = match
  if (!variant) return null
  const taskVariant = variant[0]!.toUpperCase() + variant.slice(1)
  return `${intermediates}incremental/${variant}/merge${taskVariant}Resources/merged.dir`
}
