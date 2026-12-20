// nitro uses inert metadata because its native oracle observes guest globals;
// executing a nitro metadata assignment adds a global absent on native. expo
// and package versions retain their existing assignment wire contracts. both
// encodings share serialization, replacement and parsing below. module path
// identity is read by the guest router and must remain an executable last line.

export const PEACH_CONFIGURED_FILES_HOOK = '__peachInstallConfiguredFiles'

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

// footer writers append assignments or comments ahead of module path identity.
// walking that block from the end finds a footer, or proves it absent, without
// reading the whole bundle. returns the newline before the footer, or -1.
export function findBundleFooter(source: string, prefix: string): number {
  let end = source.length
  while (end > 0) {
    const newline = source.lastIndexOf('\n', end - 1)
    if (newline < 0) return -1
    const line = newline + 1
    if (source.startsWith(prefix, line)) return newline
    if (!isFooterBlockLine(source, line, end)) return -1
    end = newline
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
  let end = source.length
  while (end > 0) {
    const newline = source.lastIndexOf('\n', end - 1)
    if (newline < 0 || !isFooterBlockLine(source, newline + 1, end)) break
    end = newline
  }
  return { code: source.slice(0, end), footers: source.slice(end) }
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
  const identity = findBundleFooter(source, 'globalThis.__sootsimModulePaths=')
  return identity < 0
    ? source + footer
    : source.slice(0, identity) + footer + source.slice(identity)
}
