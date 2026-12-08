import { SDKHandle } from '../sdk/wire'
import {
  classifyScheme,
  dataUriFontExtension,
  fontExtension,
  isBenignRegisterError,
} from './map'
import {
  CFErrorGetCode,
  CFURL,
  CTFontDescriptor,
  CTFontDescriptorCopyAttribute,
  CTFontManagerCopyAvailableFontFamilyNames,
  CTFontManagerCopyAvailablePostScriptNames,
  CTFontManagerCreateFontDescriptorsFromURL,
  CTFontManagerError,
  CTFontManagerRegisterFontsForURL,
  FileManager,
  HTTPURLResponse,
  kCTFontNameAttribute,
  NSArray,
  NSData,
  NSString,
  NSURL,
  URLSession,
} from './sdk'
import type { CryptoApi } from '../crypto/types'
import type { OneFonts } from '../specs/OneFonts.nitro'

// runtime font loading for UI.Fonts. one path: make the uri a local
// file, register it for the process, then check the name. only the observed
// schemes ship: file:// is used as is, http(s):// is downloaded to
// Caches/one-fonts/<sha256 of url>.<ext>.
function fontsError(code: string, detail: string): Error {
  return Object.assign(new Error(`Fonts.load: ${detail}`), { code: `E_FONTS_${code}` })
}

// synchronous and live, so it is also true for embedded and system fonts:
// the PostScript registry first, then the family registry, as the swift's
// UIFont lookup plus family check did. there is no JS record of names.
function isLoaded(name: string): boolean {
  const postScript = new NSArray(CTFontManagerCopyAvailablePostScriptNames().$handle)
  if (postScript.contains(name)) return true
  const families = new NSArray(CTFontManagerCopyAvailableFontFamilyNames().$handle)
  return families.contains(name)
}

const BASE64_CHARS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'

function decodeBase64(encoded: string): ArrayBuffer | null {
  const clean = encoded.replace(/\s+/g, '')
  if (clean.length === 0 || clean.length % 4 === 1) return null
  const pad = clean.endsWith('==') ? 2 : clean.endsWith('=') ? 1 : 0
  const out = new Uint8Array(((clean.length * 3) >> 2) - pad)
  let o = 0
  for (let i = 0; i < clean.length; i += 4) {
    const a = BASE64_CHARS.indexOf(clean[i])
    const b = BASE64_CHARS.indexOf(clean[i + 1])
    const c = clean[i + 2] === '=' ? 0 : BASE64_CHARS.indexOf(clean[i + 2])
    const d = clean[i + 3] === '=' ? 0 : BASE64_CHARS.indexOf(clean[i + 3])
    if (a < 0 || b < 0 || c < 0 || d < 0) return null
    const triple = (a << 18) | (b << 12) | (c << 6) | d
    out[o++] = (triple >> 16) & 255
    if (o < out.length) out[o++] = (triple >> 8) & 255
    if (o < out.length) out[o++] = triple & 255
  }
  return out.buffer
}

async function resolveCacheSlot(
  key: string,
  ext: string,
  name: string,
  digestString: CryptoApi['digestString'],
): Promise<{ directory: string; file: string; fileURL: NSURL; exists: boolean }> {
  const failed = (detail: string) => fontsError('DOWNLOAD', `"${name}" ${detail}`)
  const roots = FileManager.default.urls('cachesDirectory', ['userDomainMask'])
  const cachesRoot = roots[0]
  if (!cachesRoot) throw failed('could not be downloaded')
  const hash = await digestString('SHA-256', key, { encoding: 'hex' })
  const directory = NSURL.initString(cachesRoot)?.appendingPathComponentIsDirectory(
    'one-fonts',
    true,
  )
  if (!directory) throw failed('could not be downloaded')
  const file = NSURL.initString(directory)?.appendingPathComponent(`${hash}.${ext}`)
  if (!file) throw failed('could not be downloaded')
  const fileURL = NSURL.initString(file)
  if (!fileURL) throw failed('could not be downloaded')
  return {
    directory,
    file,
    fileURL,
    exists: FileManager.default.fileExistsAtPath(fileURL.path ?? ''),
  }
}

function writeCachedFont(
  directory: string,
  file: string,
  bytes: ArrayBuffer,
  name: string,
): void {
  try {
    FileManager.default.createDirectoryAtWithIntermediateDirectoriesAttributes(
      directory,
      true,
    )
    NSData.initData(bytes).writeToOptions(file, ['atomic'])
  } catch {
    throw fontsError('DOWNLOAD', `"${name}" could not be downloaded`)
  }
}

async function cachedFile(
  url: NSURL,
  name: string,
  digestString: CryptoApi['digestString'],
): Promise<NSURL> {
  const failed = (detail: string) => fontsError('DOWNLOAD', `"${name}" ${detail}`)
  const slot = await resolveCacheSlot(
    url.absoluteString ?? '',
    fontExtension(url.pathExtension),
    name,
    digestString,
  )
  if (slot.exists) return slot.fileURL
  // async network i/o, as the swift's utility-queue dispatch did: a remote
  // transfer must never block the js thread. unsuccessful http rejects like
  // Data(contentsOf:)'s read error did; an error body is never cached.
  let result: readonly [ArrayBuffer, unknown]
  try {
    result = await URLSession.shared.dataFrom(url.absoluteString ?? '')
  } catch {
    throw failed('could not be downloaded')
  }
  const response = result[1]
  const status =
    response instanceof HTTPURLResponse
      ? response.statusCode
      : response instanceof SDKHandle
        ? new HTTPURLResponse(response.$handle).statusCode
        : 0
  if (status < 200 || status > 299) throw failed('could not be downloaded')
  const bytes = result[0]
  if (bytes.byteLength === 0) throw failed('downloaded zero bytes')
  writeCachedFont(slot.directory, slot.file, bytes, name)
  return slot.fileURL
}

async function cachedDataFile(
  uri: string,
  name: string,
  digestString: CryptoApi['digestString'],
): Promise<NSURL> {
  const comma = uri.indexOf(',')
  const header = comma === -1 ? '' : uri.slice(5, comma)
  if (comma === -1 || !/;base64$/i.test(header)) {
    throw fontsError('URI', `"${name}" data uri must be base64 encoded`)
  }
  const slot = await resolveCacheSlot(
    uri,
    dataUriFontExtension(header),
    name,
    digestString,
  )
  if (slot.exists) return slot.fileURL
  const bytes = decodeBase64(uri.slice(comma + 1))
  if (!bytes || bytes.byteLength === 0) {
    throw fontsError('URI', `"${name}" data uri has invalid font bytes`)
  }
  writeCachedFont(slot.directory, slot.file, bytes, name)
  return slot.fileURL
}

// the name attribute arrives as a native string handle (CFTypeRef-out
// preserves the class); description reads an NSString's own content.
function stringValue(value: unknown): string | null {
  if (typeof value === 'string') return value
  if (value instanceof NSString) return value.description
  if (value instanceof SDKHandle) return new NSString(value.$handle).description
  return null
}

function providedNames(fileRef: CFURL): string[] {
  const found = CTFontManagerCreateFontDescriptorsFromURL(fileRef)
  if (!found) return []
  const descriptors = new NSArray(found.$handle)
  const names: string[] = []
  for (let index = 0; index < descriptors.count; index += 1) {
    const raw = descriptors.object(index)
    const descriptor =
      raw instanceof CTFontDescriptor
        ? raw
        : raw instanceof SDKHandle
          ? new CTFontDescriptor(raw.$handle)
          : null
    if (!descriptor) continue
    const name = stringValue(
      CTFontDescriptorCopyAttribute(descriptor, kCTFontNameAttribute),
    )
    if (name !== null && name !== '') names.push(name)
  }
  return names
}

async function registerFile(name: string, fileURL: NSURL): Promise<NSURL> {
  const fileRef = new CFURL(fileURL.$handle)
  const { $ret: registered, $out } = CTFontManagerRegisterFontsForURL(fileRef, 'process')
  if (!registered && $out.error) {
    const kind = CTFontManagerError.init(CFErrorGetCode($out.error))
    if (!isBenignRegisterError(kind)) {
      throw fontsError('REGISTER', `"${name}" could not be registered`)
    }
  }
  if (!isLoaded(name)) {
    const realNames = providedNames(fileRef)
    const provided =
      realNames.length === 0 ? '' : `, file provides ${realNames.join(', ')}`
    throw fontsError(
      'NAME',
      `"${name}" is not usable after registration (expected the PostScript name${provided})`,
    )
  }
  return fileURL
}

async function register(
  name: string,
  url: NSURL,
  isRemote: boolean,
  digestString: CryptoApi['digestString'],
): Promise<NSURL> {
  let fileURL = url
  if (isRemote) {
    fileURL = await cachedFile(url, name, digestString)
  } else if (!FileManager.default.fileExistsAtPath(fileURL.path ?? '')) {
    throw fontsError('URI', `"${name}" points at a missing file`)
  }
  return registerFile(name, fileURL)
}

export function fontsNative(
  digestString: CryptoApi['digestString'],
  onRegistered?: (name: string, uri: string | null) => void | Promise<void>,
) {
  return {
    isLoaded,
    async load(name, uri) {
      if (isLoaded(name)) return
      if (/^data:/i.test(uri)) {
        const fileURL = await registerFile(
          name,
          await cachedDataFile(uri, name, digestString),
        )
        await onRegistered?.(name, fileURL.absoluteString)
        return
      }
      const url = NSURL.initString(uri)
      if (!url) throw fontsError('URI', `"${name}" is not a usable uri`)
      const scheme = classifyScheme(url.scheme)
      if (scheme === 'unsupported') {
        throw fontsError(
          'URI',
          `"${name}" uses an unsupported uri scheme "${(url.scheme ?? '').toLowerCase()}"`,
        )
      }
      const fileURL = await register(name, url, scheme === 'remote', digestString)
      await onRegistered?.(name, fileURL.absoluteString)
    },
  } satisfies Pick<OneFonts, 'load' | 'isLoaded'>
}
