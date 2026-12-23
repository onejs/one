import { parseSync, Visitor, type Node } from '@one/bundler/oxc'
import { SourceEdits } from '@one/bundler/source-edits'
import { macSdkFacadeId, sdkFacades } from '../../one-v3/native/apple/sdk/facades'
import type { CompilerPlugin } from '@one/bundler'
import type { NativeAotModule } from '@one/native-engine/types'

type Facade = {
  barrel: NativeAotModule
  index: NativeAotModule
  root: NativeAotModule | undefined
  imports: Set<string>
  namespace: boolean
}

function identifierName(node: Node) {
  if (node.type === 'Identifier') return node.name
  if (node.type === 'Literal' && typeof node.value === 'string') return node.value
}

// an unused sdk constant read should not run when the compiled app loads its facade.
function pruneGlobals({ barrel, index, imports }: Facade) {
  const parsedBarrel = parseSync(barrel.id, barrel.contents)
  const parsedIndex = parseSync(index.id, index.contents)
  if (parsedBarrel.errors.length || parsedIndex.errors.length) return

  const definitions = new Map<string, Node>()
  const exports = new Map<string, string>()
  const nonReferences = new Set<Node>()
  for (const node of parsedBarrel.program.body) {
    if (
      node.type === 'VariableDeclaration' &&
      node.kind === 'const' &&
      node.declarations.length === 1
    ) {
      const [declaration] = node.declarations
      const { id, init } = declaration
      if (
        id.type === 'Identifier' &&
        init?.type === 'CallExpression' &&
        init.callee.type === 'Identifier' &&
        init.callee.name === '$callSDK0' &&
        init.arguments.length === 3 &&
        init.arguments[0]?.type === 'Literal' &&
        typeof init.arguments[0].value === 'number' &&
        init.arguments[1]?.type === 'UnaryExpression' &&
        init.arguments[1].operator === 'void' &&
        init.arguments[2]?.type === 'ArrayExpression' &&
        !init.arguments[2].elements.length
      ) {
        definitions.set(id.name, node)
        nonReferences.add(id)
      }
    }
    if (node.type !== 'ExportNamedDeclaration' || node.source) continue
    for (const specifier of node.specifiers) {
      const local = identifierName(specifier.local)
      const exported = identifierName(specifier.exported)
      if (local && exported) exports.set(exported, local)
      nonReferences.add(specifier.local)
      nonReferences.add(specifier.exported)
    }
  }
  const referenced = new Set<string>()
  new Visitor({
    Property(node) {
      if (!node.computed && !node.shorthand) nonReferences.add(node.key)
    },
    MemberExpression(node) {
      if (!node.computed) nonReferences.add(node.property)
    },
    Identifier(node) {
      if (!nonReferences.has(node)) referenced.add(node.name)
    },
  }).visit(parsedBarrel.program)
  for (const name of imports) referenced.add(exports.get(name) ?? name)
  const indexExports = parsedIndex.program.body.filter(
    (node) =>
      node.type === 'ExportNamedDeclaration' &&
      index.dependencies[node.source?.value ?? ''] === barrel.id,
  )
  for (const node of indexExports) {
    if (node.type !== 'ExportNamedDeclaration') continue
    for (const specifier of node.specifiers) {
      const local = identifierName(specifier.local)
      if (local && imports.has(identifierName(specifier.exported) ?? ''))
        referenced.add(exports.get(local) ?? local)
    }
  }

  const removed = new Set<string>()
  const barrelSource = new SourceEdits(barrel.contents)
  for (const [name, node] of definitions) {
    if (referenced.has(name)) continue
    barrelSource.remove(node.start, node.end)
    removed.add(name)
  }
  if (!removed.size) return

  for (const node of parsedBarrel.program.body) {
    if (node.type !== 'ExportNamedDeclaration' || node.source || !node.specifiers.length)
      continue
    const retained = node.specifiers
      .filter(({ local }) => !removed.has(identifierName(local) ?? ''))
      .map(({ start, end }) => barrel.contents.slice(start, end))
    if (retained.length !== node.specifiers.length)
      barrelSource.overwrite(node.start, node.end, `export { ${retained.join(', ')} };`)
  }
  const indexSource = new SourceEdits(index.contents)
  for (const node of indexExports) {
    if (node.type !== 'ExportNamedDeclaration') continue
    const retained = node.specifiers
      .filter(({ local }) => {
        const name = identifierName(local) ?? ''
        return !removed.has(exports.get(name) ?? name)
      })
      .map(({ start, end }) => index.contents.slice(start, end))
    if (retained.length !== node.specifiers.length) {
      if (!retained.length) indexSource.remove(node.start, node.end)
      else
        indexSource.overwrite(
          node.start,
          node.end,
          `export { ${retained.join(', ')} } from ${JSON.stringify(node.source?.value)};`,
        )
    }
  }
  barrel.contents = barrelSource.toString()
  index.contents = indexSource.toString()
}

export function pruneUnusedSdkFacadeGlobals(modules: NativeAotModule[]) {
  const byId = new Map(modules.map((module) => [module.id, module]))
  const facades = new Map<string, Facade>()
  for (const barrel of modules) {
    if (!barrel.id.startsWith(sdkFacades)) continue
    const framework = /^(\w+)\/_barrel\.mjs$/.exec(
      barrel.id.slice(sdkFacades.length),
    )?.[1]
    if (!framework) continue
    const index = byId.get(sdkFacades + framework + '/index.mjs')
    if (!index) continue
    const root = byId.get(sdkFacades + framework + '.mjs')
    const facade = { barrel, index, root, imports: new Set<string>(), namespace: false }
    for (const module of [barrel, index, root]) if (module) facades.set(module.id, facade)
  }

  for (const module of modules) {
    const targets = new Map<string, Facade>()
    for (const [specifier, id] of Object.entries(module.dependencies)) {
      const facade = facades.get(id)
      if (!facade || facade.namespace) continue
      targets.set(specifier, facade)
    }
    if (!targets.size) continue
    const parsed = parseSync(module.id, module.contents, {
      lang: module.loader === 'json' ? 'js' : module.loader,
      sourceType: 'unambiguous',
    })
    if (parsed.errors.length) {
      for (const facet of targets.values()) facet.namespace = true
      continue
    }
    const staticSources = new Set<Node>()
    const bind = (facet: Facade, name: Node) => {
      const binding = identifierName(name)
      if (binding) facet.imports.add(binding)
      else facet.namespace = true
    }
    for (const node of parsed.program.body) {
      if (
        node.type !== 'ImportDeclaration' &&
        node.type !== 'ExportNamedDeclaration' &&
        node.type !== 'ExportAllDeclaration'
      )
        continue
      if (!node.source) continue
      const facet = targets.get(node.source.value)
      if (!facet) continue
      staticSources.add(node.source)
      const target = module.dependencies[node.source.value]
      if (
        (module === facet.index &&
          node.type === 'ExportNamedDeclaration' &&
          target === facet.barrel.id) ||
        (module === facet.root &&
          node.type === 'ExportAllDeclaration' &&
          !node.exported &&
          target === facet.index.id)
      )
        continue
      if (node.type === 'ExportAllDeclaration') facet.namespace = true
      else if (node.type === 'ImportDeclaration') {
        for (const specifier of node.specifiers) {
          if (specifier.type === 'ImportSpecifier') bind(facet, specifier.imported)
          else facet.namespace = true
        }
      } else {
        for (const { local } of node.specifiers) bind(facet, local)
      }
    }
    new Visitor({
      Literal(node) {
        if (typeof node.value !== 'string' || staticSources.has(node)) return
        const facet = targets.get(node.value)
        if (facet) facet.namespace = true
      },
    }).visit(parsed.program)
  }
  for (const facade of new Set(facades.values()))
    if (!facade.namespace) pruneGlobals(facade)
}

function sdkDispatchId(call: Node | null | undefined) {
  if (
    call?.type !== 'CallExpression' ||
    call.callee.type !== 'Identifier' ||
    (call.callee.name !== 'callSDK' && call.callee.name !== 'callSDKAsync')
  )
    return
  const id = call.arguments[1]
  if (id?.type === 'Literal' && typeof id.value === 'number') return id.value
}

function sdkMethodId(fn: Node) {
  if (fn.type !== 'FunctionDeclaration' && fn.type !== 'FunctionExpression') return
  const body = fn.body?.body
  if (body?.length !== 1) return
  const stmt = body[0]!
  if (stmt.type === 'ReturnStatement') return sdkDispatchId(stmt.argument)
  if (stmt.type === 'ExpressionStatement') return sdkDispatchId(stmt.expression)
}

function tableMappingId(value: Node) {
  if (value.type === 'Literal' && typeof value.value === 'number') return value.value
  if (value.type !== 'ObjectExpression') return
  for (const field of value.properties) {
    if (
      field.type === 'Property' &&
      identifierName(field.key) === 'id' &&
      field.value.type === 'Literal' &&
      typeof field.value.value === 'number'
    )
      return field.value.value
  }
}

function sdkBaseClass(node: Node | null | undefined): string | undefined {
  if (node?.type === 'Identifier') return node.name
  if (node?.type === 'TSAsExpression' || node?.type === 'ParenthesizedExpression')
    return sdkBaseClass(node.expression)
}

export function pruneUnselectedMacSdkEntries(
  modules: NativeAotModule[],
  selectedEntries: ReadonlyMap<string, ReadonlySet<number>>,
  selectedProtocols: ReadonlySet<string>,
  usedExports: Readonly<Record<string, readonly string[]>>,
  retainsConstructors: boolean,
) {
  for (const module of modules) {
    const framework = macSdkFacadeId.exec(module.id.replace(/^one-virtual:/, ''))?.[1]
    if (!framework) continue
    const entries = selectedEntries.get(framework)
    if (!entries) continue
    const { program, errors } = parseSync(module.id, module.contents)
    if (errors.length) continue
    const source = new SourceEdits(module.contents)
    const unused = (id: number | undefined) => id !== undefined && !entries.has(id)
    const registeredClasses = new Set(usedExports[framework])
    const classes = new Map<string, { node: Node; base: string | undefined }>()
    const pruneProperties = (
      object: Node,
      entryId: (value: Node) => number | undefined,
    ) => {
      if (object.type !== 'ObjectExpression') return
      const retained = object.properties.filter(
        (property) => property.type !== 'Property' || !unused(entryId(property.value)),
      )
      if (retained.length !== object.properties.length)
        source.overwrite(
          object.start,
          object.end,
          '{' +
            retained
              .map(({ start, end }) => module.contents.slice(start, end))
              .join(',\n') +
            '}',
        )
    }
    for (const statement of program.body) {
      const node =
        statement.type === 'ExportNamedDeclaration' ? statement.declaration : statement
      if (node?.type === 'ClassDeclaration') {
        if (node.id)
          classes.set(node.id.name, {
            node: statement,
            base: sdkBaseClass(node.superClass),
          })
        for (const member of node.body.body) {
          if (member.type !== 'MethodDefinition') continue
          const id = sdkMethodId(member.value)
          if (unused(id)) source.remove(member.start, member.end)
          else if (node.id) registeredClasses.add(node.id.name)
        }
      } else if (node?.type === 'FunctionDeclaration' && unused(sdkMethodId(node))) {
        source.remove(statement.start, statement.end)
      } else if (node?.type === 'VariableDeclaration') {
        for (const { init } of node.declarations) {
          if (!init) continue
          if (unused(sdkDispatchId(init)))
            source.overwrite(init.start, init.end, 'undefined as never')
          else pruneProperties(init, sdkMethodId)
        }
      } else if (
        node?.type === 'ExpressionStatement' &&
        node.expression.type === 'CallExpression'
      ) {
        const { callee, arguments: args } = node.expression
        if (callee.type !== 'Identifier') continue
        if (callee.name === 'registerSDKProtocol') {
          const usr = args[0]
          if (
            usr?.type === 'Literal' &&
            typeof usr.value === 'string' &&
            !selectedProtocols.has(usr.value)
          )
            source.remove(statement.start, statement.end)
        }
        const metadata = args[2]
        if (callee.name !== 'registerSDKClass' || metadata?.type !== 'ObjectExpression')
          continue
        const wrapper = args[1]
        // native handles can use the nearest registered superclass.
        if (
          !retainsConstructors &&
          wrapper?.type === 'Identifier' &&
          !registeredClasses.has(wrapper.name)
        ) {
          source.remove(statement.start, statement.end)
          continue
        }
        for (const property of metadata.properties) {
          if (property.type !== 'Property') continue
          const name = identifierName(property.key)
          if (name === 'properties' || name === 'methods')
            pruneProperties(property.value, tableMappingId)
        }
      }
    }
    if (!retainsConstructors) {
      const retained = new Set(registeredClasses)
      for (const name of retained) {
        const base = classes.get(name)?.base
        if (base) retained.add(base)
      }
      for (const [name, { node }] of classes)
        if (!retained.has(name)) source.remove(node.start, node.end)
    }
    module.contents = source.toString()
  }
}

export const lazySdkFacadeGlobals: CompilerPlugin['syntax'] = {
  filter: /\.mjs$/,
  run(source, file, environment, kind, syntax, edits) {
    if (kind !== 'file' || !file.startsWith(sdkFacades)) return
    const { binding, parent, program } = syntax()
    const framework = file.slice(sdkFacades.length).split(/[/.]/)[0]
    const lazy = new Set<Node>()
    let named = false
    const prefix = (member: string) => {
      named = true
      return '$namedSDKCall(' + JSON.stringify(framework + '.' + member) + ', () => '
    }
    for (const statement of program.body) {
      if (statement.type !== 'ExportNamedDeclaration' || statement.source) continue
      const getters: string[] = []
      for (const specifier of statement.specifiers) {
        const { local, exported } = specifier
        const entry = local.type === 'Identifier' ? binding(local, local.name) : undefined
        const declaration = entry?.declaration
        const initializer =
          declaration?.type === 'VariableDeclarator' ? declaration.init : null
        if (
          entry?.references.length !== 1 ||
          declaration?.type !== 'VariableDeclarator' ||
          initializer?.type !== 'CallExpression' ||
          initializer.callee.type !== 'Identifier' ||
          !/^\$callSDK\d+$/.test(initializer.callee.name) ||
          exported.type !== 'Identifier'
        )
          continue
        const variable = parent(declaration)
        if (
          variable?.type !== 'VariableDeclaration' ||
          variable.kind !== 'const' ||
          variable.declarations.length !== 1
        )
          continue
        // bun enumerates the esm namespace before executing the module body.
        // keep the binding visible and replace its getter before returning.
        edits().overwrite(initializer.start, initializer.end, 'void 0')
        const name = JSON.stringify(exported.name)
        lazy.add(initializer)
        const call = source.slice(initializer.start, initializer.end)
        const invoke =
          environment.mode === 'development' ? prefix(exported.name) + call + ')' : call
        getters.push(`Object.defineProperty(exports, ${name}, {
  configurable: true,
  enumerable: true,
  get() {
    const value = ${invoke};
    Object.defineProperty(exports, ${name}, { enumerable: true, value });
    return value;
  }
});`)
      }
      if (getters.length) edits().appendLeft(statement.end, '\n' + getters.join('\n'))
    }
    // the hosted guest only knows the numbers of entries it compiled. the facade
    // still has the source name of an unavailable call, including static members.
    if (environment.mode !== 'development') return
    new Visitor({
      CallExpression(node) {
        if (
          lazy.has(node) ||
          node.callee.type !== 'Identifier' ||
          !/^\$callSDK(?:Async)?\d+$/.test(node.callee.name)
        )
          return
        const parts: string[] = []
        for (let at = parent(node); at; at = parent(at)) {
          const key =
            at.type === 'MethodDefinition' || at.type === 'Property'
              ? at.key
              : at.type === 'ClassDeclaration' ||
                  at.type === 'FunctionDeclaration' ||
                  at.type === 'VariableDeclarator'
                ? at.id
                : null
          if (key?.type === 'Identifier') parts.unshift(key.name)
        }
        if (!parts.length) return
        edits().appendLeft(node.start, prefix(parts.join('.')))
        edits().appendLeft(node.end, ')')
      },
    }).visit(program)
    if (named)
      edits().appendLeft(
        program.end,
        `
function $namedSDKCall(name, call) {
  function fail(error) {
    if (error instanceof Error) error.message = name + ": " + error.message;
    throw error;
  }
  try {
    const result = call();
    return result instanceof Promise ? result.catch(fail) : result;
  } catch (error) { fail(error); }
}
`,
      )
  },
}
