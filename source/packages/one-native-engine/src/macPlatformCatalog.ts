import { fileURLToPath } from 'node:url'
import { modulePath } from '@one/bundler/host-paths'
import { analyzeModule, emptyUsage } from '@one/bundler/ios-link-set'
import { Visitor, type Node, type ObjectExpression } from '@one/bundler/oxc'
import { SourceEdits } from '@one/bundler/source-edits'
import {
  analyzeSource,
  applySourceEdits,
  importedName,
} from '../../one-bundler/src/sourceSyntax'
import type { NativeAotGraph } from '@one/native-engine/types'

const macCatalogs = new Set(
  ['app.ui.macos.ts', 'app.macos.native.ts'].map((file) =>
    modulePath(fileURLToPath(new URL(`../../one-v3/src/app/${file}`, import.meta.url))),
  ),
)

function frozenObject(node: Node | null | undefined): ObjectExpression | undefined {
  if (
    node?.type === 'CallExpression' &&
    node.callee.type === 'MemberExpression' &&
    node.callee.object.type === 'Identifier' &&
    node.callee.object.name === 'Object' &&
    !node.callee.computed &&
    node.callee.property.type === 'Identifier' &&
    node.callee.property.name === 'freeze' &&
    node.arguments.length === 1 &&
    node.arguments[0]?.type === 'ObjectExpression'
  )
    return node.arguments[0]
}

export function pruneMacPlatformCatalog(graph: NativeAotGraph, platformEntry: string) {
  if (!macCatalogs.has(platformEntry)) return
  const platform = graph.modules.find(({ id }) => id === platformEntry)
  if (!platform) return
  const usage = emptyUsage()
  const keys = new Set<string>()
  for (const { id, contents, dependencies } of graph.modules) {
    if (id === platformEntry) continue
    const importsCatalog = (specifier: string) =>
      dependencies[specifier] === platformEntry
    if (!Object.keys(dependencies).some(importsCatalog)) continue
    analyzeModule(contents, id, keys, usage, () => true, importsCatalog)
    if (usage.all) return
  }

  const syntax = analyzeSource(platform, platform.id, platform.contents)
  const one = syntax.top.bindings.get('One')?.declaration
  const catalog = one?.type === 'VariableDeclarator' && frozenObject(one.init)
  if (!catalog) return
  const edits = new SourceEdits(platform.contents)
  const omitted = new Set<Node>()
  const services = new Set<string>()
  const sourceOf = (node: Node, name: string) => {
    const binding = syntax.binding(node, name)?.declaration
    const declaration = binding && syntax.parent(binding)
    if (
      declaration?.type === 'ImportDeclaration' &&
      declaration.source.value.startsWith('../platform/')
    )
      return declaration.source.value
  }
  const text = ({ start, end }: Node) => platform.contents.slice(start, end)
  const prune = (object: ObjectExpression) => {
    const retained: string[] = []
    for (const property of object.properties) {
      const name =
        property.type === 'Property' && !property.computed && importedName(property.key)
      if (
        property.type === 'Property' &&
        name &&
        !usage.names.has(name) &&
        property.value.type === 'Identifier'
      ) {
        const source = sourceOf(property.value, property.value.name)
        if (source) {
          services.add(platform.dependencies[source] ?? source)
          omitted.add(property.value)
          continue
        }
      }
      retained.push(text(property))
    }
    return `{\n${retained.join(',\n')}\n}`
  }
  const contents = prune(catalog)
  if (!omitted.size) return
  edits.overwrite(catalog.start, catalog.end, contents)
  const removedSources = new Set<string>()
  for (const statement of syntax.program.body) {
    if (
      statement.type !== 'ExportNamedDeclaration' ||
      !statement.specifiers.length ||
      statement.exportKind === 'type'
    )
      continue
    const source = statement.source?.value
    const retained = statement.specifiers.filter((specifier) => {
      const name = importedName(specifier.exported)
      const local = importedName(specifier.local)
      if (!name || !local || usage.names.has(name) || specifier.exportKind === 'type')
        return true
      const from = source ?? sourceOf(specifier.local, local)
      if (!from || !services.has(platform.dependencies[from] ?? from)) return true
      omitted.add(specifier.local)
      return false
    })
    if (retained.length === statement.specifiers.length) continue
    if (retained.length) {
      edits.overwrite(
        statement.specifiers[0]!.start,
        statement.specifiers.at(-1)!.end,
        retained.map(text).join(', '),
      )
    } else {
      edits.remove(statement.start, statement.end)
      if (source) removedSources.add(source)
    }
  }
  for (const declaration of syntax.imports) {
    const source = declaration.source.value
    if (
      !declaration.specifiers.length ||
      !services.has(platform.dependencies[source] ?? source)
    )
      continue
    if (
      declaration.specifiers.some(({ local }) =>
        syntax
          .binding(declaration, local.name)
          ?.references.some((reference) => !omitted.has(reference)),
      )
    )
      continue
    edits.remove(declaration.start, declaration.end)
    removedSources.add(source)
  }

  const edited = applySourceEdits(platform, platform.id, edits)
  const updated = analyzeSource(edited, platform.id, edited.contents)
  new Visitor({
    Literal(node) {
      if (typeof node.value === 'string') removedSources.delete(node.value)
    },
  }).visit(updated.program)
  const byId = new Map(graph.modules.map((module) => [module.id, module]))
  const reachable = (entry: string) => {
    const seen = new Set([entry])
    for (const id of seen) {
      const module = byId.get(id)
      if (module)
        for (const target of Object.values(module.dependencies)) seen.add(target)
    }
    return seen
  }
  const before = reachable(graph.entry)
  const dependencies = { ...platform.dependencies }
  for (const source of removedSources) delete dependencies[source]
  byId.set(platform.id, {
    id: platform.id,
    sourcePath: platform.sourcePath,
    format: platform.format,
    loader: platform.loader,
    contents: edited.contents,
    get map() {
      return edited.map
    },
    dependencies,
  })
  const after = reachable(graph.entry)
  graph.modules = Array.from(byId.values()).filter(
    ({ id }) => after.has(id) || !before.has(id),
  )
}
