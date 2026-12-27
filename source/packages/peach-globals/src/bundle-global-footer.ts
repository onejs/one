// nitro uses inert metadata because its native oracle observes guest globals;
// executing a nitro metadata assignment adds a global absent on native. expo
// and package versions retain their existing assignment wire contracts. both
// encodings share serialization, replacement and parsing below. module path
// identity is read by the guest router and must remain an executable last line.

export const PEACH_CONFIGURED_FILES_HOOK = '__peachInstallConfiguredFiles'

export const HOST_ONLY_BUNDLE_FOOTERS = [
  'globalThis.__sootsimModulePaths=',
  '// peach.turbo=',
  'globalThis.__peachExpoSwift=',
  '// peach.appBundleResources=',
  'globalThis.__sootsimNativeAppIdentity=',
] as const

// the installer occupies the start of the first line. the guest can
// contain its own factories and installers on subsequent lines.
export function stripConfiguredBundlePrefix(source: string): string {
  if (!source.startsWith('(function(){')) return source
  const newline = source.indexOf('\n')
  const first = newline < 0 ? source : source.slice(0, newline)
  const hook = first.indexOf(
    'globalThis[' + JSON.stringify(PEACH_CONFIGURED_FILES_HOOK) + ']',
  )
  if (hook < 0) return source
  const end = /install\(loaded\);?\}\)\(\);/.exec(first.slice(hook))
  return end ? source.slice(hook + end.index + end[0].length) : source
}

// the prefix loads every file before the app defines a module, and a file may read the react
// native its app installed. each file runs when it is first read instead.
export function deferConfiguredBundleFiles(source: string): string {
  const end = source.length - stripConfiguredBundlePrefix(source).length
  const load = 'loaded[id]=require(id)'
  const at = source.lastIndexOf(load, end)
  if (end === 0 || at < 0) return source
  return (
    source.slice(0, at) +
    'Object.defineProperty(loaded,id,{enumerable:true,get:()=>require(id)})' +
    source.slice(at + load.length)
  )
}

interface FooterIndex {
  source: string
  blockStart: number
  stopNewline: number
  lines: ReadonlyArray<{ newline: number; line: number }>
}

let footerCache: FooterIndex[] = []
let footerCacheTimer: unknown

function getFooterIndex(source: string): FooterIndex {
  for (let i = 0; i < footerCache.length; i++) {
    if (footerCache[i]!.source === source) return footerCache[i]!
  }
  const lines: { newline: number; line: number }[] = []
  let end = source.length
  let stopNewline = -1
  while (end > 0) {
    const newline = source.lastIndexOf('\n', end - 1)
    if (newline < 0) break
    const line = newline + 1
    if (!isFooterBlockLine(source, line, end)) {
      stopNewline = newline
      break
    }
    lines.push({ newline, line })
    end = newline
  }
  const entry: FooterIndex = { source, blockStart: end, stopNewline, lines }
  if (footerCache.length >= 2) footerCache.shift()
  footerCache.push(entry)
  // release strong references shortly after boot so multi-MB bundle strings can be GC'd
  if (footerCacheTimer === undefined && typeof setTimeout === 'function') {
    const timer: unknown = setTimeout(() => {
      footerCache = []
      footerCacheTimer = undefined
    }, 500)
    footerCacheTimer = timer
    if (
      timer !== null &&
      typeof timer === 'object' &&
      'unref' in timer &&
      typeof timer.unref === 'function'
    ) {
      timer.unref()
    }
  }
  return entry
}

// footer writers append assignments or comments ahead of module path identity.
// walking that block from the end finds a footer, or proves it absent, without
// reading the whole bundle. returns the newline before the footer, or -1.
export function findBundleFooter(source: string, prefix: string): number {
  const index = getFooterIndex(source)
  for (let i = 0; i < index.lines.length; i++) {
    const entry = index.lines[i]!
    if (source.startsWith(prefix, entry.line)) return entry.newline
  }
  if (index.stopNewline >= 0 && source.startsWith(prefix, index.stopNewline + 1)) {
    return index.stopNewline
  }
  return -1
}

function isFooterBlockLine(source: string, line: number, end: number): boolean {
  return (
    line === end ||
    source.startsWith('globalThis.', line) ||
    source.startsWith('//', line)
  )
}

// the whole trailing block the readers above walk, split from the code before
// it. a rewrite of the code (minification) must leave the block as written:
// a minifier reprints each footer's JSON as an object literal and moves legal
// comments after it, so no reader would find the footer again.
export function splitBundleFooterBlock(source: string): {
  code: string
  footers: string
} {
  const { blockStart } = getFooterIndex(source)
  return { code: source.slice(0, blockStart), footers: source.slice(blockStart) }
}

function bytesMatchAscii(bytes: Uint8Array, offset: number, ascii: string): boolean {
  if (offset < 0 || offset + ascii.length > bytes.byteLength) return false
  for (let i = 0; i < ascii.length; i++) {
    if (bytes[offset + i] !== ascii.charCodeAt(i)) return false
  }
  return true
}

function isFooterBlockLineBytes(bytes: Uint8Array, line: number, end: number): boolean {
  return (
    line === end ||
    bytesMatchAscii(bytes, line, 'globalThis.') ||
    bytesMatchAscii(bytes, line, '//')
  )
}

// byte-level equivalent of stripHostBundleFooters + getFooterIndex so constrained
// hosts can decode the executable body once without allocating a full unstripped string.
export function splitHostFooterBytes(
  bytes: Uint8Array,
  hostOnlyPrefixes: readonly string[],
): { bodyEnd: number; footerBlockStart: number } {
  let end = bytes.byteLength
  while (end > 0) {
    const b = bytes[end - 1]!
    if (b === 0x20 || b === 0x09 || b === 0x0a || b === 0x0d) end--
    else break
  }
  let pos = end
  const findPrevNewline = (from: number) => {
    for (let i = from - 1; i >= 0; i--) {
      if (bytes[i] === 0x0a) return i
    }
    return -1
  }
  const lastNl = findPrevNewline(pos)
  if (lastNl >= 0 && bytesMatchAscii(bytes, lastNl + 1, '//# sourceMappingURL=')) {
    pos = lastNl
  }
  let stripped = false
  for (;;) {
    const nl = findPrevNewline(pos)
    if (nl < 0) break
    const lineStart = nl + 1
    if (!hostOnlyPrefixes.some((prefix) => bytesMatchAscii(bytes, lineStart, prefix)))
      break
    pos = nl
    stripped = true
  }
  const bodyEnd = stripped ? pos : bytes.byteLength
  let footerBlockStart = pos
  while (footerBlockStart > 0) {
    const nl = findPrevNewline(footerBlockStart)
    if (nl < 0) break
    if (!isFooterBlockLineBytes(bytes, nl + 1, footerBlockStart)) break
    footerBlockStart = nl
  }
  return { bodyEnd, footerBlockStart }
}

function readFooter(
  source: string,
  prefix: string,
  suffix: string,
  name: string,
): unknown {
  const start = findBundleFooter(source, prefix)
  if (start < 0) return null
  const end = source.indexOf('\n', start + 1)
  const line = source.slice(start + 1, end < 0 ? undefined : end)
  if (!line.endsWith(suffix)) throw new Error(`${name} footer is truncated`)
  const value: unknown = JSON.parse(
    line.slice(prefix.length, suffix ? -suffix.length : undefined),
  )
  if (value === null) throw new Error(`${name} footer has no metadata`)
  return value
}

export function readBundleGlobalFooter(source: string, name: string): unknown {
  return readFooter(source, `globalThis.${name}=`, ';', name)
}

// transport metadata is parsed before evaluation and has no guest JS effect.
export function readBundleMetadataFooter(source: string, name: string): unknown {
  return readFooter(source, `// peach.${name}=`, '', name)
}

export function stripBundleMetadataFooter(source: string, name: string): string {
  const start = findBundleFooter(source, `// peach.${name}=`)
  if (start < 0) return source
  const end = source.indexOf('\n', start + 1)
  return source.slice(0, start) + (end < 0 ? '' : source.slice(end))
}

// removes the footer line so a rewrite of the bundle's code (minification)
// cannot reshape it; the caller inserts the value again afterwards.
export function detachBundleGlobalFooter(
  source: string,
  name: string,
): { source: string; value: unknown } {
  return detachFooter(source, `globalThis.${name}=`, ';', name)
}

function detachFooter(
  source: string,
  prefix: string,
  suffix: string,
  name: string,
): { source: string; value: unknown } {
  const start = findBundleFooter(source, prefix)
  if (start < 0) return { source, value: null }
  const value = readFooter(source, prefix, suffix, name)
  const end = source.indexOf('\n', start + 1)
  return { source: source.slice(0, start) + (end < 0 ? '' : source.slice(end)), value }
}

export function insertBundleGlobalFooter(
  source: string,
  name: string,
  value: unknown,
): string {
  return insertFooter(source, `globalThis.${name}=`, ';', name, value)
}

export function insertBundleMetadataFooter(
  source: string,
  name: string,
  value: unknown,
): string {
  return insertFooter(source, `// peach.${name}=`, '', name, value)
}

function findHostOnlyFooterSuffixStart(source: string): number {
  let end = source.length
  while (end > 0) {
    const c = source.charCodeAt(end - 1)
    if (c === 0x20 || c === 0x09 || c === 0x0a || c === 0x0d) end--
    else break
  }
  let pos = end
  if (pos > 0) {
    const lastNl = source.lastIndexOf('\n', pos - 1)
    if (lastNl >= 0 && source.startsWith('//# sourceMappingURL=', lastNl + 1)) {
      pos = lastNl
    }
  }
  let suffixStart = -1
  while (pos > 0) {
    const nl = source.lastIndexOf('\n', pos - 1)
    if (nl < 0) break
    const lineStart = nl + 1
    if (!HOST_ONLY_BUNDLE_FOOTERS.some((item) => source.startsWith(item, lineStart)))
      break
    suffixStart = nl
    pos = nl
  }
  return suffixStart
}

// Executable footers go ahead of the contiguous host-only footer suffix so
// splitHostFooterBytes/stripHostBundleFooters still strip every host-only line,
// while host-only footers stay before __sootsimModulePaths so it remains last.
export function findBundleFooterInsertionIndex(source: string, prefix: string): number {
  const isHostOnly = HOST_ONLY_BUNDLE_FOOTERS.some((item) => item === prefix)
  if (!isHostOnly) {
    const hostSuffix = findHostOnlyFooterSuffixStart(source)
    if (hostSuffix >= 0) return hostSuffix
  }
  return findBundleFooter(source, 'globalThis.__sootsimModulePaths=')
}

function insertFooter(
  source: string,
  prefix: string,
  suffix: string,
  name: string,
  value: unknown,
): string {
  source = detachFooter(source, prefix, suffix, name).source
  const json = JSON.stringify(value)
    .replace(/\u2028/g, '\\u2028')
    .replace(/\u2029/g, '\\u2029')
    .replace(/<\//g, '<\\/')
  const footer = `\n${prefix}${json}${suffix}`
  const insertion = findBundleFooterInsertionIndex(source, prefix)
  return insertion < 0
    ? source + footer
    : source.slice(0, insertion) + footer + source.slice(insertion)
}
