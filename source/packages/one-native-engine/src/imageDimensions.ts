import { createRequire } from 'node:module'
import { compileDOMSelectorList } from '@one/runtime/core/web/dom-stylesheet'
import { generate, parse, type CssNode } from 'css-tree'

const pngSignature = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a])

export async function imageDimensions(bytes: Buffer) {
  const size = await readDimensions(bytes)
  if (
    size &&
    Number.isFinite(size.width) &&
    Number.isFinite(size.height) &&
    size.width > 0 &&
    size.height > 0
  )
    return size
}

function readDimensions(bytes: Buffer) {
  if (bytes.length >= 33 && bytes.subarray(0, 8).equals(pngSignature)) {
    if (bytes.readUInt32BE(8) === 13 && bytes.toString('ascii', 12, 16) === 'IHDR')
      return { width: bytes.readUInt32BE(16), height: bytes.readUInt32BE(20) }
    return
  }
  if (bytes[0] === 0xff && bytes[1] === 0xd8) return jpegDimensions(bytes)
  const signature = bytes.toString('ascii', 0, 6)
  if (bytes.length >= 13 && (signature === 'GIF87a' || signature === 'GIF89a'))
    return { width: bytes.readUInt16LE(6), height: bytes.readUInt16LE(8) }
  if (
    bytes.toString('ascii', 0, 4) === 'RIFF' &&
    bytes.toString('ascii', 8, 12) === 'WEBP'
  )
    return webpDimensions(bytes)
  if (bytes.toString('ascii', 4, 8) === 'ftyp') return heifDimensions(bytes)
  if (bytes[0] === 0xff && bytes[1] === 0xfe)
    return svgDimensions(bytes.toString('utf16le'))
  return svgDimensions(bytes.toString('utf8'))
}

function jpegDimensions(bytes: Buffer) {
  for (let offset = 2; offset < bytes.length; ) {
    if (bytes[offset++] !== 0xff) return
    while (bytes[offset] === 0xff) offset++
    const marker = bytes[offset++]
    if (marker === 0xda || marker === 0xd9) return
    if (marker === 1 || (marker !== undefined && marker >= 0xd0 && marker <= 0xd7))
      continue
    if (marker === undefined || offset + 2 > bytes.length) return
    const size = bytes.readUInt16BE(offset)
    if (size < 2 || offset + size > bytes.length) return
    if (marker >= 0xc0 && marker <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(marker)) {
      if (size >= 8)
        return {
          width: bytes.readUInt16BE(offset + 5),
          height: bytes.readUInt16BE(offset + 3),
        }
      return
    }
    offset += size
  }
}

function webpDimensions(bytes: Buffer) {
  const length = Math.min(bytes.length, 8 + bytes.readUInt32LE(4))
  for (let start = 12; start + 8 <= length; ) {
    const chunk = bytes.toString('ascii', start, start + 4)
    const size = bytes.readUInt32LE(start + 4)
    const data = start + 8
    if (data + size > length) return
    if (chunk === 'VP8X' && size >= 10)
      return {
        width: 1 + bytes.readUIntLE(data + 4, 3),
        height: 1 + bytes.readUIntLE(data + 7, 3),
      }
    if (chunk === 'VP8L' && size >= 5 && bytes[data] === 0x2f) {
      const bits = bytes.readUInt32LE(data + 1)
      return { width: 1 + (bits & 0x3fff), height: 1 + ((bits >>> 14) & 0x3fff) }
    }
    if (chunk === 'VP8 ' && size >= 10 && bytes.readUIntBE(data + 3, 3) === 0x9d012a)
      return {
        width: bytes.readUInt16LE(data + 6) & 0x3fff,
        height: bytes.readUInt16LE(data + 8) & 0x3fff,
      }
    start = data + size + (size % 2)
  }
}

function* boxes(bytes: Buffer) {
  for (let start = 0; start + 8 <= bytes.length; ) {
    let size = bytes.readUInt32BE(start)
    const type = bytes.toString('ascii', start + 4, start + 8)
    const header = size === 1 ? 16 : 8
    if (size === 1) {
      if (start + header > bytes.length) return
      size = Number(bytes.readBigUInt64BE(start + 8))
    } else if (size === 0) size = bytes.length - start
    if (size < header || start + size > bytes.length) return
    yield { type, data: bytes.subarray(start + header, start + size) }
    start += size
  }
}

function box(bytes: Buffer, name: string) {
  for (const entry of boxes(bytes)) if (entry.type === name) return entry.data
}

function heifDimensions(bytes: Buffer) {
  const meta = box(bytes, 'meta')?.subarray(4)
  const primary = meta && box(meta, 'pitm')
  const properties = meta && box(meta, 'iprp')
  const container = properties && box(properties, 'ipco')
  if (!primary || !properties || !container || primary.length < 6) return
  if (primary[0] !== 0 && primary.length < 8) return
  const id = primary[0] === 0 ? primary.readUInt16BE(4) : primary.readUInt32BE(4)
  const entries = [...boxes(container)]
  const associated = new Map<string, Buffer>()
  for (const { type, data } of boxes(properties)) {
    if (type !== 'ipma' || data.length < 8) continue
    const idSize = data[0] === 0 ? 2 : 4
    const indexSize = data[3]! & 1 ? 2 : 1
    const count = data.readUInt32BE(4)
    let offset = 8
    for (let index = 0; index < count; index++) {
      if (offset + idSize + 1 > data.length) return
      const itemId = data.readUIntBE(offset, idSize)
      const associations = data[offset + idSize]!
      offset += idSize + 1
      if (offset + associations * indexSize > data.length) return
      if (itemId === id) {
        for (let i = 0; i < associations; i++) {
          const property = data.readUIntBE(offset + i * indexSize, indexSize)
          const entry = entries[(property & (indexSize === 2 ? 0x7fff : 0x7f)) - 1]
          if (entry) associated.set(entry.type, entry.data)
        }
        break
      }
      offset += associations * indexSize
    }
  }
  const extent = associated.get('ispe')
  if (!extent || extent.length < 12) return
  let width = extent.readUInt32BE(4)
  let height = extent.readUInt32BE(8)
  const aperture = associated.get('clap')
  if (aperture && aperture.length >= 32) {
    width = Math.round(aperture.readUInt32BE(0) / aperture.readUInt32BE(4))
    height = Math.round(aperture.readUInt32BE(8) / aperture.readUInt32BE(12))
  }
  if ((associated.get('irot')?.[0] ?? 0) & 1) return { width: height, height: width }
  return { width, height }
}

const svgUnits: Readonly<Record<string, number>> = {
  px: 1,
  in: 72,
  cm: 72 / 2.54,
  mm: 72 / 25.4,
  pt: 1,
  pc: 12,
}

let svgFont: Promise<Uint8Array<ArrayBuffer>> | undefined

async function drawnSvgDimensions(source: string) {
  const { prepareSvgRenderer } = await import('@one/runtime/svg-renderer')
  const Resvg = await prepareSvgRenderer(() =>
    Bun.file(
      createRequire(import.meta.url).resolve('@resvg/resvg-wasm/index_bg.wasm'),
    ).arrayBuffer(),
  )
  const font = /<(?:[\w.-]+:)?text[\s/>]/.test(source)
    ? {
        fontBuffers: [
          await (svgFont ??= Bun.file(
            createRequire(import.meta.url).resolve(
              '@fontsource/arimo/files/arimo-latin-400-normal.woff2',
            ),
          ).bytes()),
        ],
        defaultFontFamily: 'Arimo',
        sansSerifFamily: 'Arimo',
      }
    : undefined
  const svg = new Resvg(source, { dpi: 72, font })
  try {
    const bounds = svg.getBBox()
    if (!bounds) return
    try {
      return { width: Math.round(bounds.width), height: Math.round(bounds.height) }
    } finally {
      bounds.free()
    }
  } finally {
    svg.free()
  }
}

function svgLength(value: string | undefined, fontSize = 12) {
  const length = /^([+-]?(?:\d*\.\d+|\d+\.?\d*)(?:e[+-]?\d+)?)\s*([a-z]*)$/i.exec(
    value?.trim() ?? '',
  )
  if (!length) return NaN
  const unit = length[2]?.toLowerCase() || 'px'
  const scale = unit === 'em' ? fontSize : unit === 'ex' ? fontSize / 2 : svgUnits[unit]
  return Number(length[1]) * (scale ?? NaN)
}

function applySvgViewportStyles(
  source: string,
  opening: string,
  attributes: Map<string, string>,
) {
  const priority = new Map<string, number>()
  const root = opening.replace(/\s*\/?>$/, ' data-svg-root=""/>')
  const apply = (items: Iterable<CssNode>, specificity: number) => {
    for (const item of items) {
      if (item.type !== 'Declaration') continue
      const name = item.property.toLowerCase()
      if (name !== 'width' && name !== 'height' && name !== 'font-size') continue
      const score = specificity + (item.important ? 2 ** 44 : 0)
      if ((priority.get(name) ?? -1) > score) continue
      priority.set(name, score)
      attributes.set(name, generate(item.value))
    }
  }
  for (const [, css] of source.matchAll(/<style(?:\s[^>]*)?>([\s\S]*?)<\/style\s*>/g)) {
    const sheet = parse(css ?? '')
    if (sheet.type !== 'StyleSheet') continue
    for (const rule of sheet.children) {
      if (rule.type !== 'Rule' || rule.prelude.type !== 'SelectorList') continue
      for (const item of rule.prelude.children) {
        const selector = generate(item)
        const specificity = compileDOMSelectorList(selector)?.[0]?.specificity
        if (!specificity) continue
        const score =
          specificity.ids * 2 ** 28 + specificity.classes * 2 ** 14 + specificity.tags
        const matcher = new HTMLRewriter()
        try {
          matcher.on(selector.replace(/:root\b/g, '[data-svg-root]'), {
            element: () => apply(rule.block.children, score),
          })
        } catch {
          continue
        }
        matcher.transform(root)
      }
    }
  }
  const inline = attributes.get('style')
  if (inline) {
    const declarations = parse(inline, { context: 'declarationList' })
    if (declarations.type === 'DeclarationList') apply(declarations.children, 2 ** 42)
  }
}

function svgDimensions(source: string) {
  const opening = /<(?:[\w.-]+:)?svg(?=[\s/>])(?:[^"'<>]|"[^"]*"|'[^']*')*>/.exec(
    source.replace(/<!--[\s\S]*?-->/g, ''),
  )?.[0]
  if (!opening) return
  const attributes = new Map<string, string>()
  for (const [, name, , value] of opening.matchAll(/\s([\w:.-]+)\s*=\s*(["'])(.*?)\2/gs))
    attributes.set(name!, value!)
  applySvgViewportStyles(source, opening, attributes)
  const fontSize = svgLength(attributes.get('font-size')) || 12
  let width = svgLength(attributes.get('width'), fontSize)
  let height = svgLength(attributes.get('height'), fontSize)
  const viewBox = attributes
    .get('viewBox')
    ?.trim()
    .split(/[\s,]+/)
    .map(Number)
  const [, , w = 0, h = 0] = viewBox ?? []
  if (viewBox?.length === 4 && w > 0 && h > 0) {
    if (Number.isNaN(width)) width = Number.isNaN(height) ? w : (height * w) / h
    if (Number.isNaN(height)) height = (width * h) / w
  }
  if (Number.isFinite(width) && Number.isFinite(height))
    return { width: Math.round(width), height: Math.round(height) }
  // svg without a viewport is sized by its drawn bounds.
  return drawnSvgDimensions(source)
}
