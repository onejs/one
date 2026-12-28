import { type Dirent, readdirSync, readFileSync, statSync } from 'node:fs'
import { basename, dirname, extname, isAbsolute, join, resolve } from './hostPaths'
import { createPathsMatcher, getTsconfig } from './tsconfigPaths'
import type { CompilerPlugin } from './types'

const sourceExtensions = ['.tsx', '.ts', '.mjs', '.js', '.jsx']
// the order the full resolver tries a file named without its extension
const fileExtensions = ['.tsx', '.ts', '.jsx', '.js', '.mjs', '.cjs', '.json']

export function webPlatform(root: string, tsConfigPaths: boolean): CompilerPlugin {
  const config = tsConfigPaths ? getTsconfig(root) : null
  const matchPath = config && createPathsMatcher(config)
  // most candidates are absent, so one listing per directory replaces a stat per
  // candidate; a changed directory mtime means an entry was added or removed
  const listings = new Map<string, { mtime: number; names: Map<string, Dirent> }>()
  const entries = (directory: string) => {
    const stats = statSync(directory, { throwIfNoEntry: false })
    if (!stats?.isDirectory()) return
    let listing = listings.get(directory)
    if (listing?.mtime !== stats.mtimeMs) {
      const names = new Map<string, Dirent>()
      for (const entry of readdirSync(directory, { withFileTypes: true }))
        names.set(entry.name, entry)
      listing = { mtime: stats.mtimeMs, names }
      listings.set(directory, listing)
    }
    return listing.names
  }
  // the full resolver returns real paths and applies a package's browser field to
  // its own files, so a plain file is found here only where neither changes it
  const plainDirectories = new Map<string, { real: boolean; remapped: boolean }>()
  const plainDirectory = (directory: string): { real: boolean; remapped: boolean } => {
    let known = plainDirectories.get(directory)
    if (known) return known
    const parent = dirname(directory)
    const above =
      parent === directory ? { real: true, remapped: false } : plainDirectory(parent)
    const names = entries(directory)
    const manifest = names?.get('package.json')?.isFile()
      ? JSON.parse(readFileSync(join(directory, 'package.json'), 'utf8'))
      : undefined
    known = {
      real:
        above.real &&
        (parent === directory ||
          !!entries(parent)?.get(basename(directory))?.isDirectory()),
      remapped: manifest
        ? typeof manifest.browser === 'object' && manifest.browser !== null
        : above.remapped,
    }
    plainDirectories.set(directory, known)
    return known
  }
  return {
    name: 'one:web-platform',
    resolve(specifier, importer, environment) {
      const ending = extname(specifier)
      const extension = sourceExtensions.includes(ending) ? ending : ''
      const paths = isAbsolute(specifier)
        ? [specifier]
        : specifier.startsWith('.') && isAbsolute(importer)
          ? [resolve(dirname(importer), specifier)]
          : (matchPath?.(specifier) ?? [])
      const platforms = environment.consumer === 'server' ? ['server', 'web'] : ['web']
      for (const path of paths) {
        // a dependency that names its file keeps it, as its own platform does
        const variants = !extension || !path.includes('/node_modules/')
        const bases = extension
          ? [path.slice(0, -extension.length)]
          : [path, join(path, 'index')]
        for (const base of bases) {
          const directory = dirname(base)
          const names = entries(directory)
          if (!names) continue
          const name = basename(base)
          const entry = names.get(name)
          // let the full resolver handle an existing asset such as icon.png
          if (ending && !extension && entry && !entry.isDirectory()) return
          if (variants)
            for (const platform of platforms)
              for (const suffix of extension ? [extension] : sourceExtensions) {
                const file = `${name}.${platform}${suffix}`
                if (names.has(file)) return { kind: 'file', path: join(directory, file) }
              }
          // production leaves ordinary imports and their package metadata to bun.
          // the dev shortcut skips files the resolver handles without extension lookup.
          if (
            environment.mode !== 'development' ||
            entry?.isFile() ||
            (base !== path && names.has('package.json')) ||
            base.includes('...')
          )
            continue
          const { real, remapped } = plainDirectory(directory)
          if (real && !remapped)
            for (const suffix of extension ? [extension] : fileExtensions)
              if (names.get(name + suffix)?.isFile())
                return { kind: 'file', path: join(directory, name + suffix) }
        }
      }
    },
  }
}
