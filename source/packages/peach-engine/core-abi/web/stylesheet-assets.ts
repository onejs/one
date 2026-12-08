import { Section } from '@one/runtime/core/web/pcssContract'

// a stylesheet's asset references are linked once when its module loads: each
// /__one/css/<hash> placeholder in the compiled program's atoms becomes the asset's
// url on this host. a cold step, so it lives outside the frame-path stylesheet host
type StylesheetAssets = readonly (readonly [key: string, url: string, suffix: string])[]

function decodeBase64(source: string): Uint8Array {
  const decoded = atob(source)
  const out = new Uint8Array(decoded.length)
  for (let i = 0; i < decoded.length; i++) out[i] = decoded.charCodeAt(i)
  return out
}

function encodeBase64(bytes: Uint8Array): string {
  let text = ''
  for (let i = 0; i < bytes.length; i += 0x8000)
    text += String.fromCharCode(...bytes.subarray(i, i + 0x8000))
  return btoa(text)
}

export function linkStylesheetAssets(source: string, assets: StylesheetAssets): string {
  return encodeBase64(linkAssets(decodeBase64(source), assets))
}

function linkAssets(source: Uint8Array, assets: StylesheetAssets) {
  const urls = new Map<string, string>()
  for (const [key, resource, suffix] of assets) {
    const url = new URL(
      resource,
      globalThis.location?.href ??
        globalThis.__oneNativeHost?.bundleURL ??
        globalThis.__peachCall?.('bundleURL'),
    )
    if (suffix) {
      const tail = new URL(suffix, 'file:///')
      for (const [name, value] of tail.searchParams) url.searchParams.append(name, value)
      url.hash = tail.hash
    }
    urls.set(key, url.href)
  }
  const input = new DataView(source.buffer, source.byteOffset, source.byteLength)
  const directoryEnd = 16 + input.getUint32(12, true) * 12
  let atoms = 16
  while (atoms < directoryEnd && input.getUint32(atoms, true) !== Section.Atoms)
    atoms += 12
  if (atoms >= directoryEnd) return source
  const start = input.getUint32(atoms + 4, true)
  const end = start + input.getUint32(atoms + 8, true)
  const decoder = new TextDecoder()
  const encoder = new TextEncoder()
  const entries: Uint8Array[] = []
  let size = 0
  for (let offset = start; offset < end; ) {
    const length = input.getUint32(offset, true)
    const text = decoder.decode(source.subarray(offset + 4, offset + 4 + length))
    const next = text.replace(
      /\/__one\/css\/[a-f0-9]{64}/g,
      (key) => urls.get(key) ?? key,
    )
    const width = 4 + Math.ceil(length / 4) * 4
    let entry = source.subarray(offset, offset + width)
    if (next !== text) {
      const bytes = encoder.encode(next)
      entry = new Uint8Array(4 + Math.ceil(bytes.length / 4) * 4)
      new DataView(entry.buffer).setUint32(0, bytes.length, true)
      entry.set(bytes, 4)
    }
    entries.push(entry)
    size += entry.length
    offset += width
  }
  const delta = start + size - end
  const output = new Uint8Array(source.length + delta)
  output.set(source.subarray(0, start))
  let offset = start
  for (const entry of entries) {
    output.set(entry, offset)
    offset += entry.length
  }
  output.set(source.subarray(end), offset)
  const directory = new DataView(output.buffer)
  directory.setUint32(atoms + 8, size, true)
  for (let section = 16; section < directoryEnd; section += 12) {
    const original = input.getUint32(section + 4, true)
    if (original >= end) directory.setUint32(section + 4, original + delta, true)
  }
  return output
}
