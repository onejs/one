import { readdirSync } from 'node:fs'
import { basename, join, matchesGlob } from 'node:path'

export function routeFiles(
  directory: string,
  {
    ignored = [],
    native = false,
    recursive = true,
    include,
  }: {
    ignored?: readonly string[]
    native?: boolean
    recursive?: boolean
    include?: (path: string) => boolean
  } = {},
): string[] {
  const files: string[] = []
  const extension = native ? /\.(?:[jt]sx?|swift|kt)$/ : /\.[jt]sx?$/

  function visit(relative: string) {
    const root = join(directory, relative)
    for (const entry of readdirSync(root, { withFileTypes: true })) {
      const path = relative ? `${relative}/${entry.name}` : entry.name
      if (entry.isDirectory()) {
        if (recursive && entry.name !== 'node_modules') visit(path)
        continue
      }
      if (
        !extension.test(path) ||
        path === '_commands.ts' ||
        path === '_desktop.ts' ||
        (include && !include(path)) ||
        /\.d\.(?:\w+\.)?[jt]s$|\.(?:test|server|loader)\.[jt]sx?$/.test(path)
      ) {
        continue
      }
      if (
        ignored.some((pattern) => {
          if (!pattern.includes('/')) return matchesGlob(basename(path), pattern)
          return matchesGlob(path, pattern.replace(/^\.\//, ''))
        })
      )
        continue
      files.push('./' + path)
    }
  }

  visit('')
  return files.sort()
}
