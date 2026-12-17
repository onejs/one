import { lstatSync, readFileSync, readdirSync } from 'node:fs'
import { basename, dirname, isAbsolute, join, relative, resolve, sep } from 'node:path'
import { parseSync, Visitor } from 'oxc-parser'

export type ProofResolutionDirectory = {
  path: string
  stems: string[]
  entries: string[]
}

export type ProofGlobRoot = { path: string; exhaustive: boolean; entries: string[] }

export function proofGlobEntries(root: string, path: string, exhaustive: boolean) {
  const entries: string[] = []
  let ancestor = root
  for (const part of path.split(sep)) {
    ancestor = join(ancestor, part)
    try {
      if (lstatSync(ancestor).isSymbolicLink())
        throw new Error(`proof glob root traverses a symlink: ${path}`)
    } catch (error) {
      if (error instanceof Error && 'code' in error && error.code === 'ENOENT') break
      throw error
    }
  }
  const pending = [path]
  while (pending.length) {
    const directory = pending.pop()!
    let children
    try {
      children = readdirSync(join(root, directory), { withFileTypes: true })
    } catch (error) {
      if (
        error instanceof Error &&
        'code' in error &&
        (error.code === 'ENOENT' || error.code === 'ENOTDIR')
      )
        continue
      throw error
    }
    for (const child of children) {
      if (!exhaustive && child.name === 'node_modules') continue
      const childPath = join(directory, child.name)
      if (child.isSymbolicLink())
        throw new Error(`proof glob root contains a symlink: ${childPath}`)
      entries.push(`${childPath}\0${child.isDirectory() ? 'directory' : 'file'}`)
      if (child.isDirectory()) pending.push(childPath)
    }
  }
  return entries.sort()
}

export function captureProofGlobRoots(
  root: string,
  viteRoot: string,
  inputs: Record<string, string | null>,
): ProofGlobRoot[] {
  root = resolve(root)
  const roots = new Map<string, boolean>()
  for (const [file, hash] of Object.entries(inputs)) {
    const within = relative(root, file)
    if (
      !hash ||
      !/\.[cm]?[jt]sx?$/.test(file) ||
      isAbsolute(within) ||
      within === '..' ||
      within.startsWith(`..${sep}`) ||
      within.split(sep).includes('node_modules')
    )
      continue
    const source = readFileSync(file, 'utf8')
    if (!source.includes('import.meta.glob')) continue
    const parsed = parseSync(file, source)
    if (parsed.errors.length) throw new Error(`cannot read proof glob source: ${within}`)
    new Visitor({
      CallExpression(node) {
        const callee = node.callee
        if (
          callee.type !== 'MemberExpression' ||
          callee.computed ||
          callee.object.type !== 'MetaProperty' ||
          callee.object.meta.name !== 'import' ||
          callee.object.property.name !== 'meta' ||
          callee.property.type !== 'Identifier' ||
          callee.property.name !== 'glob'
        )
          return
        const argument = node.arguments[0]
        const patterns =
          argument?.type === 'ArrayExpression' ? argument.elements : [argument]
        let base = dirname(file)
        let exhaustive = false
        const options = node.arguments[1]
        if (options) {
          if (options.type !== 'ObjectExpression')
            throw new Error(`proof glob options are not static: ${within}`)
          for (const property of options.properties) {
            if (property.type !== 'Property' || property.computed)
              throw new Error(`proof glob options are not static: ${within}`)
            const key =
              property.key.type === 'Identifier'
                ? property.key.name
                : property.key.type === 'Literal'
                  ? property.key.value
                  : null
            if (key === 'base') {
              if (
                property.value.type !== 'Literal' ||
                typeof property.value.value !== 'string'
              )
                throw new Error(`proof glob base is not static: ${within}`)
              const value = property.value.value
              base = value.startsWith('/')
                ? resolve(viteRoot, `.${value}`)
                : resolve(dirname(file), value)
            }
            if (key === 'exhaustive') {
              if (
                property.value.type !== 'Literal' ||
                typeof property.value.value !== 'boolean'
              )
                throw new Error(`proof glob exhaustive option is not static: ${within}`)
              exhaustive = property.value.value
            }
          }
        }
        for (const pattern of patterns) {
          const value =
            pattern?.type === 'Literal' && typeof pattern.value === 'string'
              ? pattern.value
              : pattern?.type === 'TemplateLiteral' && pattern.expressions.length === 0
                ? pattern.quasis[0]?.value.raw
                : undefined
          if (!value) throw new Error(`proof glob pattern is not static: ${within}`)
          if (value.startsWith('!')) continue
          if (!value.startsWith('.') && !value.startsWith('/'))
            throw new Error(`proof glob uses an unresolved alias: ${within}: ${value}`)
          const patternPath = value.startsWith('/')
            ? resolve(viteRoot, `.${value}`)
            : resolve(base, value)
          const wildcard = patternPath.search(/[*?\[\]{}()!+]/)
          const prefix = wildcard < 0 ? patternPath : patternPath.slice(0, wildcard)
          const directory = prefix.endsWith(sep) ? prefix.slice(0, -1) : dirname(prefix)
          const path = relative(root, directory)
          if (!path || isAbsolute(path) || path === '..' || path.startsWith(`..${sep}`))
            throw new Error(`proof glob root is not scoped to the repository: ${within}`)
          roots.set(path, exhaustive || roots.get(path) === true)
        }
      },
    }).visit(parsed.program)
  }
  return [...roots]
    .sort(([left], [right]) => left.localeCompare(right))
    .map(([path, exhaustive]) => ({
      path,
      exhaustive,
      entries: proofGlobEntries(root, path, exhaustive),
    }))
}

function stem(name: string) {
  return name
    .normalize('NFC')
    .toLowerCase()
    .replace(/(?<=.)\.[^.]+$/, '')
    .replace(/\.(?:ios|android|native|web)$/, '')
}

export function proofResolutionEntries(
  root: string,
  path: string,
  stems: readonly string[],
) {
  const directory = join(root, path)
  const wanted = new Set(stems)
  try {
    return readdirSync(directory, { withFileTypes: true })
      .filter((entry) => wanted.has(stem(entry.name)))
      .map(
        (entry) =>
          `${entry.name}\0${entry.isDirectory() ? 'directory' : entry.isSymbolicLink() ? 'link' : 'file'}`,
      )
      .sort()
  } catch (error) {
    if (
      error instanceof Error &&
      'code' in error &&
      (error.code === 'ENOENT' || error.code === 'ENOTDIR')
    )
      return []
    throw error
  }
}

export function captureProofResolutionDirectories(
  root: string,
  paths: Iterable<string>,
): ProofResolutionDirectory[] {
  root = resolve(root)
  const directories = new Map<string, Set<string>>()
  for (const input of paths) {
    let current = resolve(input)
    let path = relative(root, current)
    if (
      isAbsolute(path) ||
      path === '..' ||
      path.startsWith(`..${sep}`) ||
      path.split(sep).includes('node_modules')
    )
      continue
    while (path) {
      const parent = dirname(current)
      const parentPath = relative(root, parent) || '.'
      const stems = directories.get(parentPath) ?? new Set<string>()
      stems.add(stem(basename(current)))
      directories.set(parentPath, stems)
      current = parent
      path = relative(root, current)
    }
  }
  return [...directories]
    .sort(([left], [right]) => left.localeCompare(right))
    .map(([path, names]) => {
      const stems = [...names].sort()
      return { path, stems, entries: proofResolutionEntries(root, path, stems) }
    })
}
