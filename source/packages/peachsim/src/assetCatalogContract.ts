// the asset data exchanged by project hosts and the private renderer.
export const SF_SYMBOL_METRICS_CATALOG_FILE = 'metrics-dict.bin.gz'
export const SWIFT_RESOURCE_PATH = '/__peach/swift-res/'
export const BUNDLE_CATALOG = 'Assets.peach.json'

// flat rasters share a format list. catalog vectors are enumerated separately.
export const RASTER_EXTENSIONS: ReadonlySet<string> = new Set([
  '.avif',
  '.bmp',
  '.gif',
  '.heic',
  '.heif',
  '.ico',
  '.jpeg',
  '.jpg',
  '.png',
  '.webp',
])

export function sfSymbolMetricsFilename(catalogVersion: string): string {
  return `metrics-${catalogVersion}-rows.bin`
}

export interface SwiftImageSource {
  uri: string
  scale: number
  appearance?: 'light' | 'dark'
  renderingMode?: 'template' | 'original'
  pixelSize?: { width: number; height: number }
  startup?: boolean
  interaction?: boolean
}

// the scale variants stay available until the runtime knows its device.
export type SwiftImageVariants = SwiftImageSource[]

export function isSwiftImageVariants(value: unknown): value is SwiftImageVariants {
  return (
    Array.isArray(value) &&
    value.length > 0 &&
    value.every(
      (image) =>
        typeof image === 'object' &&
        image !== null &&
        typeof image.uri === 'string' &&
        typeof image.scale === 'number' &&
        Number.isFinite(image.scale) &&
        image.scale > 0 &&
        (image.pixelSize === undefined ||
          (typeof image.pixelSize === 'object' &&
            image.pixelSize !== null &&
            Number.isInteger(image.pixelSize.width) &&
            image.pixelSize.width > 0 &&
            Number.isInteger(image.pixelSize.height) &&
            image.pixelSize.height > 0)) &&
        (image.appearance === undefined ||
          image.appearance === 'light' ||
          image.appearance === 'dark') &&
        (image.renderingMode === undefined ||
          image.renderingMode === 'template' ||
          image.renderingMode === 'original') &&
        (image.startup === undefined || typeof image.startup === 'boolean') &&
        (image.interaction === undefined || typeof image.interaction === 'boolean'),
    )
  )
}

// a recording applies to every scale of the same appearance. first paint wins
// when a later interaction also uses a startup image.
export function markStartupCatalogImages(
  resources: SwiftImageResources | undefined,
  urls: ReadonlySet<string>,
  interactions: ReadonlySet<string>,
): SwiftImageResources | undefined {
  if (!resources) return resources
  const out: SwiftImageResources = {}
  for (const [bundle, table] of Object.entries(resources)) {
    const nextTable: Record<string, SwiftImageVariants> = {}
    for (const [name, variants] of Object.entries(table)) {
      const phases = new Map<SwiftImageSource['appearance'], 'startup' | 'interaction'>()
      for (const variant of variants) {
        if (urls.has(variant.uri)) phases.set(variant.appearance, 'startup')
        else if (!phases.has(variant.appearance) && interactions.has(variant.uri))
          phases.set(variant.appearance, 'interaction')
      }
      nextTable[name] = variants.map(
        ({ startup: _startup, interaction: _interaction, ...source }) => {
          const phase = phases.get(source.appearance)
          return phase ? { ...source, [phase]: true } : source
        },
      )
    }
    out[bundle] = nextTable
  }
  return out
}

export function scaledImageSource(
  variants: SwiftImageVariants | undefined,
  deviceScale: number,
  appearance: SwiftImageSource['appearance'] = 'light',
): SwiftImageSource | undefined {
  if (!variants) return undefined
  const matching = variants.some((variant) => variant.appearance === appearance)
    ? appearance
    : undefined
  return (
    variants.find(
      (image) => image.appearance === matching && image.scale >= deviceScale,
    ) ?? variants.findLast((image) => image.appearance === matching)
  )
}

// relative bundle path to the asset names owned by that bundle; '.' is main.
export type SwiftImageResources = Record<string, Record<string, SwiftImageVariants>>

// an app catalog color resolves by appearance or names a system color.
export type AppCatalogColor = { light: string; dark: string } | { system: string }

// the premultiplied sRGB rendition SwiftUI passes to a shader image argument.
export interface SfSymbolShaderImage {
  readonly width: number
  readonly height: number
  readonly pixels: Uint8Array<ArrayBuffer>
}

// UIImage's ordered monochrome layers and unrounded content bearings. a layer
// with a variable threshold turns off below it; one without never does.
export interface SfSymbolImageDrawing {
  referencePointSize: number
  basePointSize: number
  baselineOffsetUnrounded: number
  // coreui's glyph cap height at basePointSize, before scale rounding
  capHeightUnrounded: number
  referenceCanvasSize: readonly [number, number]
  insets: readonly [number, number, number, number]
  layers: readonly { d: string; opacity: number; eraser: boolean; threshold?: number }[]
  // an image view reflects a flippable drawing under right to left
  flippable?: boolean
  // automatic variable mode draws the value along the paths rather than
  // turning layers off by threshold
  variableDraw?: boolean
  // automatic rendering draws the symbol hierarchically: coreui's preferred
  // rendering mode (desktopcomputer's tertiary screen in a tab bar)
  hierarchical?: boolean
  // coreui's own right to left rendition, which replaces the drawing there
  rightToLeft?: SfSymbolImageDrawing
}

// a symbol's palette layers, bottom first, in its monochrome outline's space.
// level is the palette slot a layer paints in (0 primary, 1 secondary, 2
// tertiary); a layer with a variable threshold turns off below it, as its
// image layer does. frame is the box of the symbol's image in that space.
export interface SfSymbolPalette {
  frame: readonly number[]
  layers: readonly { d: string; level: number; threshold?: number }[]
}

export interface SfSymbolImageMetadata extends Omit<
  SfSymbolImageDrawing,
  'layers' | 'rightToLeft'
> {
  layers: readonly { opacity: number; eraser: boolean }[]
  rightToLeft?: SfSymbolImageMetadata
}

// the drawing a symbol image view shows in its laid out direction
export function sfSymbolImageForDirection(
  drawing: SfSymbolImageMetadata,
  rightToLeft: boolean,
): SfSymbolImageMetadata {
  return rightToLeft && drawing.rightToLeft ? drawing.rightToLeft : drawing
}

// roundtrip Float64 decimal coordinates with shared svg verb programs.
export interface SfSymbolPathEncoding {
  format: 'float64-table'
  coordinates: string
  programs: readonly string[]
  paths: readonly (readonly [number, string])[]
}

export interface SfSymbolVector {
  viewBox: '0 0 24 24'
  advance: number
  // swiftui's Image(systemName:) box, x, y, width, height in viewBox units.
  // a custom catalog symbol keeps the ink here. its layout box is the ink
  // plus customLayout.
  box?: readonly [number, number, number, number]
  // a custom catalog symbol's layout around that ink. side bearings are in
  // viewBox units and scale with the font. verticalOutset is top, bottom in
  // points, added after the ink snaps outward to pixels. descent is how far
  // the ink reaches below the template's baseline, in viewBox units.
  customLayout?: {
    bearings: readonly [number, number]
    verticalOutset: readonly [number, number]
    descent: number
  }
  // the UIImage box at the same configuration, which uikit image views lay
  // out and fit
  uiImageBox?: readonly [number, number, number, number]
  controlBoxes?: Record<string, readonly [number, number, number]>
  layers: readonly { d: string; color?: string }[]
  image?: SfSymbolImageDrawing
  imageAliases?: Readonly<Record<string, SfSymbolImageDrawing>>
}

// the three symbol scales. the symbol font draws each as its own glyph
// (uniXXXXXX.small, .medium, .large), not as one glyph resized.
export const SF_SYMBOL_SCALES = ['small', 'medium', 'large'] as const
export type SfSymbolScale = (typeof SF_SYMBOL_SCALES)[number]

// the nine ui font weights at the symbol font's wght axis coordinates, the
// instances coretext draws for each weight.
export const SF_SYMBOL_WEIGHT_AXIS = {
  ultraLight: 28.93,
  thin: 112.72,
  light: 276.31,
  regular: 400,
  medium: 508,
  semibold: 590.8,
  bold: 700,
  heavy: 858.4,
  black: 1000,
} as const
export type SfSymbolWeight = keyof typeof SF_SYMBOL_WEIGHT_AXIS
// a catalog symbol as native code asks for it, by indices into the lists here
export type RecordedSymbolDrawing = readonly [
  name: string,
  scale: number,
  weight: number,
  colorMode: number,
]

export function isRecordedSymbolDrawings(
  value: unknown,
): value is RecordedSymbolDrawing[] {
  return (
    Array.isArray(value) &&
    value.every(
      (drawing) =>
        Array.isArray(drawing) &&
        drawing.length === 4 &&
        typeof drawing[0] === 'string' &&
        drawing.slice(1).every(Number.isSafeInteger),
    )
  )
}

export const SF_SYMBOL_WEIGHTS: readonly SfSymbolWeight[] = [
  'ultraLight',
  'thin',
  'light',
  'regular',
  'medium',
  'semibold',
  'bold',
  'heavy',
  'black',
]

export interface SfSymbolVariant {
  scale: SfSymbolScale
  weight: SfSymbolWeight
}

export const DEFAULT_SF_SYMBOL_VARIANT: SfSymbolVariant = {
  scale: 'medium',
  weight: 'regular',
}

// a variant's directory in the catalog: vectors/<key>/, palettes/<key>/
export function sfSymbolVariantKey(variant: SfSymbolVariant): string {
  return `${variant.scale}-${variant.weight}`
}

// an app's catalog rasters for one device scale in one file, fetched once after the app first
// paints: a little-endian u32 table length, a JSON table of raster file name to its offset and
// length past the table, then the rasters.
export type CatalogArchiveTable = Record<
  string,
  readonly [offset: number, length: number]
>

// cap eager post-paint catalog archives so large wallpapers stay on-demand
// instead of bloating network download and WebKit memory.
export const MAX_CATALOG_ARCHIVE_ENTRY_BYTES = 128 * 1024
export const MAX_CATALOG_ARCHIVE_BYTES = 4 * 1024 * 1024

export function buildCatalogArchives(
  resources: SwiftImageResources,
  readRaster: (uri: string, file: string) => Uint8Array | undefined,
): Map<number, Uint8Array> {
  const archives = new Map<number, Uint8Array>()
  // the packaged device scales cover iPhone and iPad screens.
  for (const scale of [2, 3]) {
    const candidates: Array<[string, Uint8Array]> = []
    const seen = new Set<string>()
    for (const bundle of Object.values(resources))
      for (const variants of Object.values(bundle))
        for (const appearance of ['light', 'dark'] as const) {
          const source = scaledImageSource(variants, scale, appearance)
          if (!source) continue
          const file = catalogRasterFile(source.uri)
          if (seen.has(file)) continue
          seen.add(file)
          const bytes = readRaster(source.uri, file)
          if (bytes && bytes.byteLength <= MAX_CATALOG_ARCHIVE_ENTRY_BYTES) {
            candidates.push([file, bytes])
          }
        }
    candidates.sort((a, b) => a[1].byteLength - b[1].byteLength)
    if (candidates.length) archives.set(scale, packCatalogArchive(candidates))
  }
  return archives
}

export function packCatalogArchive(rasters: Iterable<[string, Uint8Array]>): Uint8Array {
  const encoder = new TextEncoder()
  const rows: string[] = []
  const payload: Uint8Array[] = []
  let size = 6 // u32 length and the two JSON braces
  let offset = 0
  for (const [file, bytes] of rasters) {
    const entry: CatalogArchiveTable = { [file]: [offset, bytes.length] }
    const row = JSON.stringify(entry).slice(1, -1)
    const added = encoder.encode(row).length + (rows.length ? 1 : 0) + bytes.length
    if (size + added > MAX_CATALOG_ARCHIVE_BYTES) break
    size += added
    rows.push(row)
    payload.push(bytes)
    offset += bytes.length
  }
  const header = encoder.encode(`{${rows.join(',')}}`)
  const archive = new Uint8Array(size)
  new DataView(archive.buffer).setUint32(0, header.length, true)
  archive.set(header, 4)
  let at = 4 + header.length
  for (const bytes of payload) {
    archive.set(bytes, at)
    at += bytes.length
  }
  return archive
}

export function readCatalogArchive(archive: Uint8Array): Map<string, Uint8Array> {
  const view = new DataView(archive.buffer, archive.byteOffset, archive.byteLength)
  const headerLength = view.getUint32(0, true)
  const start = 4 + headerLength
  // TextDecoder refuses views of a SharedArrayBuffer; slice copies the small table out
  const table: unknown = JSON.parse(new TextDecoder().decode(archive.slice(4, start)))
  if (!table || typeof table !== 'object')
    throw new Error('invalid catalog archive table')
  const rasters = new Map<string, Uint8Array>()
  for (const [file, entry] of Object.entries(table)) {
    if (
      !Array.isArray(entry) ||
      !Number.isInteger(entry[0]) ||
      !Number.isInteger(entry[1]) ||
      entry[0] < 0 ||
      entry[1] < 0 ||
      start + entry[0] + entry[1] > archive.length
    )
      throw new Error(`invalid catalog archive entry ${file}`)
    rasters.set(file, archive.subarray(start + entry[0], start + entry[0] + entry[1]))
  }
  return rasters
}

// the raster file a catalog source url serves, the key a catalog archive files it under.
export function catalogRasterFile(uri: string): string {
  return uri.slice(uri.lastIndexOf('/') + 1)
}

// the archive a device reads: its own scale's, else the next larger, else the largest packed.
export function catalogArchiveFor(
  archives: Record<string, string> | undefined,
  deviceScale: number,
): string | undefined {
  if (!archives) return undefined
  const scales = Object.keys(archives)
    .map(Number)
    .sort((a, b) => a - b)
  const scale = scales.find((packed) => packed >= deviceScale) ?? scales.at(-1)
  return scale === undefined ? undefined : archives[scale]
}

// actool parses asset catalog Contents.json leniently, accepting trailing commas
// before } or ], leading BOMs, and C-style comments outside strings.
export function parseAssetCatalogJson(raw: string): unknown {
  const text = raw.charCodeAt(0) === 0xfeff ? raw.slice(1) : raw
  let out = ''
  let i = 0
  const skipWhitespaceAndComments = (from: number): number => {
    let j = from
    while (j < text.length) {
      const ch = text[j]!
      if (ch === ' ' || ch === '\t' || ch === '\r' || ch === '\n') {
        j++
        continue
      }
      if (ch === '/' && text[j + 1] === '/') {
        j += 2
        while (j < text.length && text[j] !== '\n') j++
        continue
      }
      if (ch === '/' && text[j + 1] === '*') {
        const close = text.indexOf('*/', j + 2)
        if (close === -1) return j
        j = close + 2
        continue
      }
      break
    }
    return j
  }
  while (i < text.length) {
    const ch = text[i]!
    if (ch === '"') {
      const start = i
      i++
      while (i < text.length) {
        const c = text[i]!
        if (c === '\\') {
          i += 2
          continue
        }
        i++
        if (c === '"') break
      }
      out += text.slice(start, i)
      continue
    }
    if (ch === '/' && text[i + 1] === '/') {
      i += 2
      while (i < text.length && text[i] !== '\n') i++
      continue
    }
    if (ch === '/' && text[i + 1] === '*') {
      const close = text.indexOf('*/', i + 2)
      if (close === -1) {
        out += text.slice(i)
        break
      }
      i = close + 2
      continue
    }
    if (ch === ',') {
      const next = skipWhitespaceAndComments(i + 1)
      if (text[next] === '}' || text[next] === ']') {
        i++
        continue
      }
    }
    out += ch
    i++
  }
  return JSON.parse(out)
}
