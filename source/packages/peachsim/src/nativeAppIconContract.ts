import {
  isSwiftImageVariants,
  parseAssetCatalogJson,
  type SwiftImageVariants,
} from './assetCatalogContract'
import { isRecord } from './is-record'

export interface NativeAppIconArtwork {
  primary?: SwiftImageVariants
  alternates: Record<string, SwiftImageVariants>
}

export function resolveNativeBundleIcons(
  icons: unknown,
  catalogNames: readonly string[],
  resolveReference: (value: string) => string,
): Record<string, unknown> | undefined {
  if (!isRecord(icons) && catalogNames.length === 0) return undefined
  const resolve = (value: unknown): unknown => {
    if (typeof value === 'string') return resolveReference(value)
    if (Array.isArray(value)) return value.map(resolve)
    if (isRecord(value))
      return Object.fromEntries(
        Object.entries(value).map(([key, entry]) => [
          resolveReference(key),
          resolve(entry),
        ]),
      )
    return value
  }
  const dictionary = isRecord(icons)
    ? Object.fromEntries(
        Object.entries(icons).map(([key, value]) => [key, resolve(value)]),
      )
    : {}
  if (catalogNames.length === 0) return dictionary
  return {
    ...dictionary,
    CFBundleAlternateIcons: {
      ...Object.fromEntries(
        catalogNames.map((name) => [name, { CFBundleIconName: name }]),
      ),
      ...(isRecord(dictionary.CFBundleAlternateIcons)
        ? dictionary.CFBundleAlternateIcons
        : {}),
    },
  }
}

export function isNativeAppIconArtwork(value: unknown): value is NativeAppIconArtwork {
  return (
    isRecord(value) &&
    (value.primary === undefined || isSwiftImageVariants(value.primary)) &&
    isRecord(value.alternates) &&
    Object.values(value.alternates).every(isSwiftImageVariants)
  )
}

export function readNativeAppIconArtwork(
  value: unknown,
): NativeAppIconArtwork | undefined {
  if (value === undefined) return undefined
  if (!isNativeAppIconArtwork(value))
    throw new Error('native app icon artwork is malformed')
  return {
    ...(value.primary ? { primary: value.primary.map((image) => ({ ...image })) } : {}),
    alternates: Object.fromEntries(
      Object.entries(value.alternates).map(([name, images]) => [
        name,
        images.map((image) => ({ ...image })),
      ]),
    ),
  }
}

export const homeIconImageName = (appIconName: string) => `${appIconName}60x60`

// only target-member resources can become installed icon artwork. names belong
// to the compiled plist, while catalog and loose-file references belong to its resources.
export function resolveNativeAppIconArtwork(
  resources: readonly string[],
  readText: (file: string) => string | null,
  resourceUri: (file: string) => string | undefined,
  icons: unknown,
  primaryName: string,
  alternateNames: readonly string[],
  resolveReference: (value: string) => string,
): NativeAppIconArtwork {
  const members = new Set(resources)
  const dictionary = isRecord(icons) ? icons : {}
  const alternates = Object.fromEntries(
    Object.entries(
      isRecord(dictionary.CFBundleAlternateIcons)
        ? dictionary.CFBundleAlternateIcons
        : {},
    ).map(([name, declaration]) => [resolveReference(name), declaration]),
  )
  const resolve = (declaration: unknown, defaultName: string): SwiftImageVariants => {
    const entry = isRecord(declaration) ? declaration : {}
    const name =
      typeof entry.CFBundleIconName === 'string'
        ? resolveReference(entry.CFBundleIconName)
        : resolveReference(defaultName)
    const catalogs = resources.filter((file) =>
      file.endsWith(`/${name}.appiconset/Contents.json`),
    )
    const populatedCatalogs: { file: string; scale: number; size: number }[][] = []
    for (const catalog of catalogs) {
      const catalogCandidates: { file: string; scale: number; size: number }[] = []
      const text = readText(catalog)
      const contents: unknown = text === null ? null : parseAssetCatalogJson(text)
      if (isRecord(contents) && Array.isArray(contents.images)) {
        for (const image of contents.images) {
          if (
            !isRecord(image) ||
            typeof image.filename !== 'string' ||
            /[/\\]/.test(image.filename) ||
            !/\.(png|jpe?g|webp)$/i.test(image.filename) ||
            image.appearances !== undefined ||
            !['iphone', 'universal', 'ios-marketing'].includes(String(image.idiom))
          )
            continue
          const file = catalog.slice(0, -'Contents.json'.length) + image.filename
          const scale = image.scale === '2x' ? 2 : image.scale === '3x' ? 3 : 1
          const size = typeof image.size === 'string' ? parseFloat(image.size) : 1024
          if (members.has(file) && Number.isFinite(size) && size > 0)
            catalogCandidates.push({ file, scale, size })
        }
      }
      if (catalogCandidates.length > 0) populatedCatalogs.push(catalogCandidates)
    }
    if (populatedCatalogs.length > 1)
      throw new Error(`native app icon catalog ${name} is ambiguous`)
    const candidates: { file: string; scale: number; size: number }[] = []
    if (populatedCatalogs.length === 1) {
      candidates.push(...populatedCatalogs[0]!)
      // iphone home artwork is the 60pt rendition; universal/marketing artwork
      // supplies an original raster when a modern single-image catalog omits it.
      const home = candidates.filter((image) => image.size === 60)
      const chosen = home.length
        ? home
        : candidates.sort((a, b) => b.size * b.scale - a.size * a.scale).slice(0, 1)
      return chosen
        .flatMap(({ file, scale }) => {
          const uri = resourceUri(file)
          return uri ? [{ uri, scale }] : []
        })
        .sort((a, b) => a.scale - b.scale)
    }
    const files = Array.isArray(entry.CFBundleIconFiles) ? entry.CFBundleIconFiles : []
    for (const iconFile of files) {
      if (typeof iconFile !== 'string' || /[/\\]/.test(iconFile)) continue
      const base = resolveReference(iconFile).replace(/\.(png|jpe?g|webp)$/i, '')
      for (const file of resources) {
        const match = /(?:^|\/)([^/]+?)(?:@([23])x)?\.(png|jpe?g|webp)$/i.exec(file)
        if (!match || match[1] !== base) continue
        candidates.push({ file, scale: Number(match[2] ?? 1), size: 60 })
      }
    }
    return candidates
      .flatMap(({ file, scale }) => {
        const uri = resourceUri(file)
        return uri ? [{ uri, scale }] : []
      })
      .sort((a, b) => a.scale - b.scale)
  }
  const primary = resolve(dictionary.CFBundlePrimaryIcon, primaryName)
  return {
    ...(primary.length ? { primary } : {}),
    alternates: Object.fromEntries(
      alternateNames.flatMap((name) => {
        const images = resolve(alternates[name], name)
        return images.length ? [[name, images]] : []
      }),
    ),
  }
}
