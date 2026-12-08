import { transformSync, type ImportDeclarationSpecifier } from '@one/bundler/oxc'
import { SourceEdits } from '@one/bundler/source-edits'
import { composeSourceMaps } from '../../one-bundler/src/sourceMap'
import {
  analyzeSource,
  applySourceEdits,
  importedName,
} from '../../one-bundler/src/sourceSyntax'
import type { NativeAotModule } from './types'

export function prepareAotCycle(module: NativeAotModule) {
  const file = module.sourcePath ?? module.id
  const { loader } = module
  let source = module.contents
  let map = module.map
  let syntax = analyzeSource(module, `${file}.${loader}`, source)
  const typescript = loader === 'ts' || loader === 'tsx'
  // the pinned AoT compiler sees type exports as esm and hides commonjs exports.
  const eraseTypes =
    typescript &&
    (syntax.program.body.some((node) => {
      if (node.type === 'ExportAllDeclaration') return node.exportKind === 'type'
      if (node.type === 'ExportDefaultDeclaration')
        return node.declaration.type === 'TSInterfaceDeclaration'
      if (node.type !== 'ExportNamedDeclaration')
        return node.type === 'TSExportAssignment'
      if (node.exportKind === 'type' || node.declaration?.type.startsWith('TS'))
        return true
      if (node.declaration && 'declare' in node.declaration && node.declaration.declare)
        return true
      return node.specifiers.some((specifier) => {
        if (specifier.exportKind === 'type') return true
        if (node.source) return false
        const name = importedName(specifier.local)
        const binding = name === undefined ? undefined : syntax.top.bindings.get(name)
        const declaration = binding && syntax.parent(binding.declaration)
        return (
          !binding ||
          (binding.declaration.type === 'ImportSpecifier' &&
            binding.declaration.importKind === 'type') ||
          (declaration?.type === 'ImportDeclaration' && declaration.importKind === 'type')
        )
      })
    }) ||
      syntax.nodes.some(
        (node) =>
          node.type === 'TSEnumDeclaration' ||
          (node.type === 'TSModuleDeclaration' && !node.declare) ||
          (node.type === 'TSImportEqualsDeclaration' &&
            node.moduleReference.type !== 'TSExternalModuleReference'),
      ))

  if (typescript) {
    const edit = new SourceEdits(source)
    if (eraseTypes) {
      // worklet lowering turns overloaded functions into const bindings while keeping their
      // TSDeclareFunction overloads, which oxc rejects as duplicate declarations.
      for (const stmt of syntax.program.body) {
        if (
          stmt.type === 'TSDeclareFunction' ||
          (stmt.type === 'ExportNamedDeclaration' &&
            stmt.declaration?.type === 'TSDeclareFunction')
        ) {
          edit.remove(stmt.start, stmt.end)
        }
      }
    }
    for (const node of syntax.nodes) {
      if (
        node.type !== 'PropertyDefinition' ||
        node.key.type === 'PrivateIdentifier' ||
        node.value ||
        node.decorators.length ||
        node.declare
      )
        continue
      // babel's typescript transform erased uninitialized public fields.
      if (eraseTypes) edit.remove(node.start, node.end)
      else {
        edit.appendLeft(node.start, 'declare ')
        if (node.definite) {
          const end = node.typeAnnotation?.start ?? node.end
          let bang = source.indexOf('!', node.key.end)
          for (const comment of syntax.parsed.comments)
            if (comment.start <= bang && bang < comment.end)
              bang = source.indexOf('!', comment.end)
          if (bang >= 0 && bang < end) edit.remove(bang, bang + 1)
        }
      }
    }
    if (edit.hasChanged()) {
      const changed = applySourceEdits(module, file, edit)
      source = changed.contents
      map = changed.map
    }
  }

  const jsx = syntax.nodes.some(
    (node) => node.type === 'JSXElement' || node.type === 'JSXFragment',
  )
  if (eraseTypes || jsx) {
    const runtime = Object.keys(module.dependencies).find((id) =>
      id.endsWith('/jsx-runtime'),
    )
    const result = transformSync(file, source, {
      lang: typescript ? loader : jsx ? 'jsx' : 'js',
      sourceType: 'module',
      reactCompiler: false,
      sourcemap: true,
      typescript: eraseTypes ? {} : 'preserve',
      jsx: {
        runtime: 'automatic',
        importSource: runtime?.slice(0, -'/jsx-runtime'.length),
      },
    })
    if (result.fatal || result.errors.length)
      throw new Error(
        `${file}: ${result.errors.map(({ message }) => message).join('\n')}`,
      )
    source = result.code
    if (result.map) {
      map = composeSourceMaps(JSON.stringify(result.map), map)
    }
  }
  const loaded = {
    contents: source,
    map,
    loader: typescript && !eraseTypes ? 'ts' : 'js',
  } satisfies Pick<NativeAotModule, 'contents' | 'map' | 'loader'>
  if (source !== module.contents)
    syntax = analyzeSource(loaded, `${file}.${loaded.loader}`, source)
  return { file, loaded, syntax }
}

export function aotTypeImports(
  source: string,
  from: string,
  specifiers: ImportDeclarationSpecifier[],
) {
  const imports: string[] = []
  const named: string[] = []
  for (const item of specifiers) {
    if (item.type === 'ImportSpecifier')
      named.push(source.slice(item.imported.start, item.end))
    else imports.push(source.slice(item.start, item.end))
  }
  if (named.length) imports.push(`{ ${named.join(', ')} }`)
  return imports.map((names) => `import type ${names} from ${JSON.stringify(from)};`)
}
