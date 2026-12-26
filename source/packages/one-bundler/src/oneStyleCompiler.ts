import { createHash } from 'node:crypto'
import { createAtomicStyles } from '../../one-v3/src/style/atomic'
import { frameworkModule } from './frameworkFiles'
import { dirname, isAbsolute, resolve } from './hostPaths'
import { platformSpecifier } from './oneUI'
import { SourceEdits } from './sourceEdits'
import { applySourceEdits, importedName, prependModuleStatements } from './sourceSyntax'
import { styleLiteral, type Literal, type LiteralResolver } from './styleLiteral'
import type {
  Atom,
  CompiledStyleEntry,
  StyleDeclaration,
} from '../../one-v3/src/style/types'
import type { Node } from './oxc'
import type { BuildEnvironment, CompilerPlugin } from './types'

const styleModule = frameworkModule('packages/one-v3/src/style/index')
const styleImports = new Set(['one', platformSpecifier, 'one/style'])
const namedStyleImport = /\bimport\s*(?:\w+\s*,\s*)?\{[^}]*\bstyle\b[^}]*\}\s*from\s*['"]/

function importsOneStyle(specifier: string, file: string) {
  if (styleImports.has(specifier)) return true
  if (!isAbsolute(specifier) && !specifier.startsWith('.')) return false
  const path = resolve(dirname(file), specifier)
  return (
    path === styleModule ||
    path === styleModule.slice(0, -3) ||
    path === dirname(styleModule)
  )
}

type NativeStyleSheets = {
  registry: string
  compile(source: string): Promise<Uint8Array>
}

function isObject(value: Literal) {
  return value !== null && typeof value === 'object'
}

export function oneStyleCompiler(
  platform: BuildEnvironment['platform'],
  media: Record<string, string> | undefined,
  styleName?: (name: string) => string | undefined,
  native?: NativeStyleSheets,
) {
  const { compile } = createAtomicStyles(platform, media)
  const rules = new Map<string, Atom[]>()
  const precompiledFiles = new Set<string>()
  const constants = new Map<string, ReadonlyMap<string, string>>()
  const plugin: CompilerPlugin = {
    name: 'one:extract-style',
    syntax: {
      filter: /\.[cm]?[jt]sx?$/,
      run(source, file, environment, kind, getSyntax, getEdits) {
        rules.delete(file)
        precompiledFiles.delete(file)
        constants.delete(file)
        if (
          kind !== 'file' ||
          environment.platform !== platform ||
          /[/\\]node_modules[/\\]/.test(file) ||
          !namedStyleImport.test(source)
        )
          return
        const syntax = getSyntax()
        const development =
          environment.mode === 'development' && environment.consumer === 'client'
        const precompiled = Boolean(native) && !development
        const carried = (platform !== 'web' && !precompiled) || development
        const fileRules: Atom[] = []
        const staticPieces = new Map<string, Map<string, string>>()
        const resolvedBindings = new Map<string, Literal | undefined>()
        const resolvingBindings = new Set<string>()
        const onlyReads = (references: readonly Node[], value: Literal) => {
          for (const reference of references) {
            if (syntax.typeOnly.has(reference)) continue
            let current = reference
            let parent = syntax.parent(current)
            while (parent?.type === 'MemberExpression' && parent.object === current) {
              current = parent
              parent = syntax.parent(current)
            }
            if (syntax.writes.has(current)) return false
            const read = styleLiteral(current, (node) =>
              node === reference ? value : resolveLiteral(node),
            )
            // a method can mutate its receiver, and a shallow copy still shares nested objects
            if (
              read === undefined ||
              (isObject(read) &&
                (parent?.type !== 'SpreadElement' || Object.values(read).some(isObject)))
            )
              return false
          }
          return true
        }
        const resolveLiteral: LiteralResolver = (identifier) => {
          const binding = syntax.binding(identifier, identifier.name)
          if (!binding || binding.scope !== syntax.top || binding.written) return
          if (resolvedBindings.has(identifier.name))
            return resolvedBindings.get(identifier.name)
          if (resolvingBindings.has(identifier.name)) return
          const declarator = binding.declaration
          if (
            declarator.type !== 'VariableDeclarator' ||
            declarator.id.type !== 'Identifier' ||
            !declarator.init
          )
            return
          const declaration = syntax.parent(declarator)
          if (declaration?.type !== 'VariableDeclaration' || declaration.kind !== 'const')
            return
          const statement = syntax.parent(declaration)
          const exported = statement?.type === 'ExportNamedDeclaration'
          const owner = exported ? syntax.parent(statement) : statement
          if (owner?.type !== 'Program') return
          resolvingBindings.add(identifier.name)
          const value = styleLiteral(declarator.init, resolveLiteral)
          const safe =
            value !== undefined &&
            (!isObject(value) || (!exported && onlyReads(binding.references, value)))
              ? value
              : undefined
          resolvingBindings.delete(identifier.name)
          resolvedBindings.set(identifier.name, safe)
          return safe
        }
        let factory: string | undefined
        let compose: string | undefined
        for (const call of syntax.calls) {
          if (call.callee.type !== 'Identifier') continue
          const binding = syntax.binding(call, call.callee.name)?.declaration
          if (
            binding?.type !== 'ImportSpecifier' ||
            binding.importKind === 'type' ||
            importedName(binding.imported) !== 'style'
          )
            continue
          const from = syntax.parent(binding)
          if (
            from?.type !== 'ImportDeclaration' ||
            from.importKind === 'type' ||
            !importsOneStyle(from.source.value, file)
          )
            continue

          const declarator = syntax.parent(call)
          const declaration = declarator && syntax.parent(declarator)
          const statement = declaration && syntax.parent(declaration)
          const owner =
            statement?.type === 'ExportNamedDeclaration'
              ? syntax.parent(statement)
              : statement
          const id =
            platform !== 'web' &&
            declarator?.type === 'VariableDeclarator' &&
            declarator.init === call &&
            declarator.id.type === 'Identifier' &&
            declaration?.type === 'VariableDeclaration' &&
            declaration.kind === 'const' &&
            owner?.type === 'Program'
              ? declarator.id.name
              : undefined
          let classes = id === undefined ? undefined : new Map<string, string>()
          for (const argument of call.arguments) {
            const literal = styleLiteral(argument, resolveLiteral)
            if (!literal || typeof literal !== 'object' || Array.isArray(literal)) {
              if (classes && literal !== false && literal !== null) {
                const earlier =
                  argument.type === 'Identifier' &&
                  syntax.binding(argument, argument.name)?.scope === syntax.top
                    ? staticPieces.get(argument.name)
                    : undefined
                if (earlier) {
                  for (const [slot, name] of earlier) {
                    classes.delete(slot)
                    classes.set(slot, name)
                  }
                } else classes = undefined
              }
              continue
            }
            const slots = new Map<string, StyleDeclaration>()
            compile(literal, slots)
            const entries: CompiledStyleEntry[] = []
            for (const [slot, atom] of slots) {
              fileRules.push(atom)
              const className = styleName?.(atom.className) ?? atom.className
              if (classes) {
                classes.delete(slot)
                classes.set(slot, atom.className)
              }
              entries.push(
                carried
                  ? [slot, atom.className, atom.rule, atom.bucket]
                  : [slot, className, atom.value],
              )
            }
            const args = [JSON.stringify(entries)]
            if (platform !== 'web' && entries.length) {
              const key = entries.map((entry) => entry[1]).join(' ')
              args.push('false', String(Bun.hash.crc32(key) || 1))
            } else if (platform === 'web' && development) args.push('true')
            factory ??= syntax.uid('compiledStyle')
            if (call.arguments.length === 1) {
              getEdits().overwrite(
                call.start,
                call.end,
                factory + '(' + args.join(',') + ')',
              )
            } else {
              getEdits().overwrite(
                argument.start,
                argument.end,
                factory + '(' + args.join(',') + ')',
              )
            }
          }
          if (id !== undefined) {
            if (classes) staticPieces.set(id, classes)
            if (call.arguments.length > 1) {
              compose ??= syntax.uid('compiledStyleComposition')
              getEdits().overwrite(call.callee.start, call.callee.end, compose)
              const classId = Bun.hash.crc32(JSON.stringify([file, id])) || 1
              getEdits().appendLeft(call.arguments[0].start, classId + ',')
            }
          }
        }
        if (!factory && !compose) return
        const imports = [
          ...(factory ? ['compiledStyle as ' + factory] : []),
          ...(compose ? ['compiledStyleComposition as ' + compose] : []),
        ]
        const statements = [
          'import {' +
            imports.join(',') +
            '} from ' +
            JSON.stringify(styleModule) +
            ';\n',
          ...(precompiled && fileRules.length && native
            ? [
                `import { registerNativeRuleBuckets as __oneStylePcss } from ${JSON.stringify(native.registry)};\n`,
              ]
            : []),
        ]
        prependModuleStatements(getEdits(), syntax, statements.join(''))
        rules.set(file, fileRules)
        if (precompiled && fileRules.length) precompiledFiles.add(file)
        if (staticPieces.size)
          constants.set(
            file,
            new Map(
              [...staticPieces].map(([name, slots]) => [
                name,
                [...slots.values()].join(' '),
              ]),
            ),
          )
      },
    },
    ...(native
      ? {
          transform: {
            filter: /\.[cm]?[jt]sx?$/,
            async run(module, file, environment, kind) {
              if (
                kind !== 'file' ||
                environment.platform !== platform ||
                typeof module.contents !== 'string' ||
                !precompiledFiles.has(file)
              )
                return
              const fileRules = rules.get(file)
              if (!fileRules?.length) return
              const byBucket = new Map<number, Map<string, string>>()
              for (const atom of fileRules) {
                let bucket = byBucket.get(atom.bucket)
                if (!bucket) byBucket.set(atom.bucket, (bucket = new Map()))
                bucket.set(atom.className, atom.rule)
              }
              const compiledBuckets = await Promise.all(
                [...byBucket.entries()]
                  .sort(([a], [b]) => a - b)
                  .map(async ([bucket, entries]) => {
                    const cssText = [...entries.values()].join('\n')
                    const bytes = await native.compile(cssText)
                    return [bucket, Buffer.from(bytes).toString('base64')] as const
                  }),
              )
              const hash = createHash('sha256')
              for (const [bucket, data] of compiledBuckets)
                hash.update(String(bucket)).update('\0').update(data).update('\0')
              const sheetId = 'one-style-pcss-' + hash.digest('hex').slice(0, 12)
              const edits = new SourceEdits(module.contents)
              edits.append(
                `\n__oneStylePcss(${JSON.stringify(sheetId)}, ${JSON.stringify(compiledBuckets)}, "pcss");\n`,
              )
              return applySourceEdits(module, file, edits)
            },
          },
        }
      : {}),
  }
  function sortedRules() {
    const deduplicated = new Map<string, Atom>()
    for (const entries of rules.values())
      for (const atom of entries) deduplicated.set(atom.className, atom)
    return [...deduplicated.values()].sort(
      (a, b) => a.bucket - b.bucket || a.className.localeCompare(b.className),
    )
  }
  return {
    plugin,
    literalClasses(file: string) {
      return constants.get(file)
    },
    classNames() {
      return sortedRules().map(({ className }) => className)
    },
    stylesheet(exclude?: { has(name: string): boolean }) {
      return sortedRules()
        .filter(({ className }) => !exclude?.has(className))
        .map(({ className, rule }) => {
          const name = styleName?.(className)
          return name ? rule.replace('.' + className, '.' + name) : rule
        })
        .join('\n')
    },
  }
}
