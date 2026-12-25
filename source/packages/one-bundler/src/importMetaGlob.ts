import { existsSync, statSync } from 'node:fs'
import { dirname, modulePath, relative, resolve } from '@one/host-paths/path'
import { oxcErrorText, parseSync, Visitor } from './oxc'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import { createPathsMatcher, getTsconfig } from './tsconfigPaths'
import type { CompilerPlugin } from './types'

function staticValue(node: unknown): unknown {
  if (typeof node !== 'object' || node === null || !('type' in node))
    throw new Error('import.meta.glob expects static arguments')
  if (node.type === 'Literal' && 'value' in node) return node.value
  if (
    node.type === 'TemplateLiteral' &&
    'expressions' in node &&
    'quasis' in node &&
    Array.isArray(node.expressions) &&
    node.expressions.length === 0 &&
    Array.isArray(node.quasis) &&
    node.quasis.length === 1
  ) {
    const part: unknown = node.quasis[0]
    if (
      typeof part === 'object' &&
      part !== null &&
      'value' in part &&
      typeof part.value === 'object' &&
      part.value !== null &&
      'cooked' in part.value
    )
      return part.value.cooked
  }
  if (
    node.type === 'ArrayExpression' &&
    'elements' in node &&
    Array.isArray(node.elements)
  )
    return node.elements.map(staticValue)
  if (
    node.type === 'ObjectExpression' &&
    'properties' in node &&
    Array.isArray(node.properties)
  ) {
    return Object.fromEntries(
      node.properties.map((property: unknown) => {
        if (
          typeof property !== 'object' ||
          property === null ||
          !('type' in property) ||
          property.type !== 'Property' ||
          !('key' in property) ||
          !('value' in property) ||
          !('computed' in property) ||
          property.computed
        )
          throw new Error('import.meta.glob expects static options')
        const key: unknown = property.key
        const name =
          typeof key === 'object' &&
          key !== null &&
          'type' in key &&
          key.type === 'Identifier' &&
          'name' in key
            ? key.name
            : staticValue(key)
        if (typeof name !== 'string')
          throw new Error('import.meta.glob option must have a string key')
        return [name, staticValue(property.value)]
      }),
    )
  }
  throw new Error('import.meta.glob expects static arguments')
}

const dynamicPattern = /(?:^|[^\\])(?:\\\\)*[*?{[]/
const nodeModules = new Bun.Glob('**/node_modules/**')

function insensitivePattern(pattern: string) {
  return pattern.replace(/\\.|\[(?:\\.|[^\]\\])*\]|[a-z]/gi, (token) => {
    if (token.startsWith('[')) {
      const negated = token[1] === '^' || token[1] === '!'
      const start = negated ? 2 : 1
      const contents = token.slice(start, -1)
      return token.slice(0, start) + contents.toLowerCase() + contents.toUpperCase() + ']'
    }
    if (token.startsWith('\\')) return token
    return '[' + token.toLowerCase() + token.toUpperCase() + ']'
  })
}

function globBase(pattern: string) {
  let directory = dirname(pattern)
  while (dynamicPattern.test(directory)) directory = dirname(directory)
  while (!existsSync(directory)) {
    const parent = dirname(directory)
    if (parent === directory) break
    directory = parent
  }
  return directory
}

export function importMetaGlob(root: string, tsConfigPaths = true): CompilerPlugin {
  root = resolve(root)
  return {
    name: 'one:import-meta-glob',
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(module, id, _environment, kind) {
        if (
          typeof module.contents !== 'string' ||
          !module.contents.includes('import.meta.glob')
        )
          return
        const source = module.contents
        const parsed = parseSync(
          id,
          source,
          /\.[cm]?js$/.test(id) ? { lang: 'jsx' } : undefined,
        )
        if (parsed.errors.length) throw new Error(oxcErrorText(source, parsed.errors))
        const edits = new SourceEdits(source)
        const imports: string[] = []
        const watchFiles = new Set(module.watchFiles ?? [])
        const watchDirectories = new Set(module.watchDirectories ?? [])
        let changed = false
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
            if (node.arguments.length < 1 || node.arguments.length > 2)
              throw new Error('import.meta.glob expects one or two arguments')
            const patternsValue = staticValue(node.arguments[0])
            const patterns =
              typeof patternsValue === 'string' ? [patternsValue] : patternsValue
            if (
              !Array.isArray(patterns) ||
              !patterns.every((pattern) => typeof pattern === 'string')
            )
              throw new Error('import.meta.glob expects a string or array of strings')
            const value = node.arguments[1] ? staticValue(node.arguments[1]) : {}
            if (typeof value !== 'object' || value === null || Array.isArray(value))
              throw new Error('import.meta.glob options must be an object')
            const options = Object.fromEntries(Object.entries(value))
            for (const [key, option] of Object.entries(options)) {
              if (
                ![
                  'as',
                  'eager',
                  'import',
                  'query',
                  'base',
                  'exhaustive',
                  'caseSensitive',
                ].includes(key)
              )
                throw new Error(`unknown import.meta.glob option: ${key}`)
              if (
                ['eager', 'exhaustive', 'caseSensitive'].includes(key) &&
                typeof option !== 'boolean'
              )
                throw new Error(`import.meta.glob option ${key} must be a boolean`)
              if (['as', 'import', 'base'].includes(key) && typeof option !== 'string')
                throw new Error(`import.meta.glob option ${key} must be a string`)
              if (
                key === 'query' &&
                typeof option !== 'string' &&
                (typeof option !== 'object' || option === null || Array.isArray(option))
              )
                throw new Error('import.meta.glob query must be a string or object')
            }
            const base = typeof options.base === 'string' ? options.base : undefined
            if (
              base &&
              !base.startsWith('/') &&
              !base.startsWith('./') &&
              !base.startsWith('../')
            )
              throw new Error('import.meta.glob base must start with /, ./, or ../')
            if (options.as && options.query)
              throw new Error('import.meta.glob as and query cannot be combined')
            const queryValue = options.query ?? options.as
            let query = ''
            if (typeof queryValue === 'string')
              query = queryValue ? `?${queryValue.replace(/^\?/, '')}` : ''
            else if (typeof queryValue === 'object' && queryValue !== null) {
              const params = new URLSearchParams()
              for (const [key, value] of Object.entries(queryValue)) {
                if (!['string', 'number', 'boolean'].includes(typeof value))
                  throw new Error(`import.meta.glob query ${key} must be a scalar`)
                params.append(key, String(value))
              }
              const encoded = params.toString()
              if (encoded) query = `?${encoded}`
            }
            if (
              (options.as === 'raw' || options.as === 'url') &&
              options.import &&
              options.import !== 'default' &&
              options.import !== '*'
            )
              throw new Error('import.meta.glob as raw or url requires a default import')
            const importerDir = kind === 'file' ? dirname(id) : root
            const baseDir = base
              ? base.startsWith('/')
                ? resolve(root, `.${base}`)
                : resolve(importerDir, base)
              : importerDir
            const absolute = patterns.map((pattern) => {
              const negative = pattern.startsWith('!')
              const input = negative ? pattern.slice(1) : pattern
              const aliased =
                !input.startsWith('/') &&
                !input.startsWith('./') &&
                !input.startsWith('../') &&
                !input.startsWith('**')
              let tsconfig: ReturnType<typeof getTsconfig> = null
              if (aliased && tsConfigPaths) {
                try {
                  tsconfig = getTsconfig(importerDir)
                } catch {
                  tsconfig = null
                }
              }
              const mapped = tsconfig
                ? createPathsMatcher(tsconfig)?.(input)?.[0]
                : undefined
              if (aliased && !mapped)
                throw new Error(`cannot resolve import.meta.glob pattern: ${pattern}`)
              if (aliased && tsconfig) watchFiles.add(tsconfig.path)
              if (kind === 'virtual' && !base && !input.startsWith('/'))
                throw new Error(
                  'relative import.meta.glob in a virtual module needs a base',
                )
              const result =
                mapped ??
                (input.startsWith('/')
                  ? resolve(root, `.${input}`)
                  : resolve(baseDir, input))
              return `${negative ? '!' : ''}${result}`
            })
            const exhaustive = options.exhaustive === true
            const exclusions = absolute
              .filter((pattern) => pattern.startsWith('!'))
              .map(
                (pattern) =>
                  new Bun.Glob(
                    options.caseSensitive === false
                      ? insensitivePattern(pattern.slice(1))
                      : pattern.slice(1),
                  ),
              )
            const matched = new Set<string>()
            const isVisible = (path: string) => exhaustive || !nodeModules.match(path)
            for (const pattern of absolute) {
              if (pattern.startsWith('!')) continue
              const directory = globBase(pattern)
              watchDirectories.add(directory)
              const globPattern = relative(directory, pattern)
              const glob =
                options.caseSensitive === false
                  ? insensitivePattern(globPattern)
                  : globPattern
              const scan = {
                cwd: directory,
                absolute: true,
                dot: exhaustive,
                followSymlinks: true,
              }
              for (const entry of new Bun.Glob(glob).scanSync(scan)) {
                const file = modulePath(entry)
                if (
                  file !== id &&
                  isVisible(file) &&
                  !exclusions.some((exclude) => exclude.match(file))
                )
                  matched.add(file)
              }
              const parentPattern = dirname(glob)
              if (dynamicPattern.test(parentPattern))
                for (const entry of new Bun.Glob(parentPattern).scanSync({
                  ...scan,
                  onlyFiles: false,
                })) {
                  const child = modulePath(entry)
                  if (
                    isVisible(child) &&
                    statSync(child, { throwIfNoEntry: false })?.isDirectory()
                  )
                    watchDirectories.add(child)
                }
            }
            const files = [...matched].sort()
            const relativeKeys = patterns.every(
              (pattern) => pattern.startsWith('.') || pattern.startsWith('!'),
            )
            const onlyKeys = /\bObject\.keys\(\s*$/.test(source.slice(0, node.start))
            const props = files.map((file, index) => {
              const keyBase = base ? baseDir : relativeKeys ? importerDir : root
              let key = relative(keyBase, file)
              if (!key.startsWith('../'))
                key = `${!base && !relativeKeys ? '/' : './'}${key}`
              if (onlyKeys) return `${JSON.stringify(key)}:0`
              let specifier = relative(importerDir, file)
              if (!specifier.startsWith('../')) specifier = `./${specifier}`
              specifier += query
              const requested =
                options.import ??
                (options.as === 'raw' || options.as === 'url' ? 'default' : undefined)
              const named =
                typeof requested === 'string' && requested !== '*' ? requested : undefined
              if (options.eager === true) {
                const variable = `__one_glob_${node.start}_${index}`
                imports.push(
                  named
                    ? `import { ${JSON.stringify(named)} as ${variable} } from ${JSON.stringify(specifier)};`
                    : `import * as ${variable} from ${JSON.stringify(specifier)};`,
                )
                return `${JSON.stringify(key)}:${variable}`
              }
              return `${JSON.stringify(key)}:()=>import(${JSON.stringify(specifier)})${named ? `.then(module=>module[${JSON.stringify(named)}])` : ''}`
            })
            edits.overwrite(node.start, node.end, `({${props.join(',')}})`)
            changed = true
          },
        }).visit(parsed.program)
        if (!changed) return
        if (imports.length) edits.prepend(`${imports.join('\n')}\n`)
        const map = edits
          .generateMap({ source: id, includeContent: true, hires: 'boundary' })
          .toString()
        return {
          ...module,
          contents: edits.toString(),
          watchFiles: [...watchFiles],
          watchDirectories: [...watchDirectories],
          map: composeSourceMaps(map, module.map),
        }
      },
    },
  }
}
