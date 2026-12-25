import { createHash } from 'node:crypto'
import { pathToFileURL } from 'node:url'
import { relative } from '@one/host-paths/path'
import { workerGlobals } from './backgroundWorker'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import { analyzeSource } from './sourceSyntax'
import type { ImportDeclaration, Node } from './oxc'
import type { LoadedModule } from './types'

export interface NativeBackgroundEntry {
  file: string
  name: string
  importer: string
  module: LoadedModule
}

export async function extractNativeBackground(
  module: LoadedModule,
  id: string,
  root: string,
  options?: {
    bundleForDev?: (entries: NativeBackgroundEntry[]) => Promise<{
      workers: ReadonlyMap<string, string>
      watchFiles: string[]
      watchDirectories: string[]
    }>
    renderCall?: (entry: NativeBackgroundEntry) => { worker: string; call: string }
    clientImport?: { specifier: string; name: string }
  },
) {
  const source = module.contents
  if (
    typeof source !== 'string' ||
    !/['"]use background['"]/.test(source) ||
    !['js', 'jsx', 'ts', 'tsx'].includes(module.loader)
  )
    return

  const syntax = analyzeSource(module, id, source)
  const app = new SourceEdits(source)
  const entries: NativeBackgroundEntry[] = []
  const calls: { entry: NativeBackgroundEntry; start: number; end: number }[] = []
  const fail = (node: Node, message: string): never => {
    const line = source.slice(0, node.start).split('\n').length
    throw new Error(`[one background] ${id}:${line}: ${message}`)
  }
  const mappedModule = (code: SourceEdits): LoadedModule => {
    const map = code
      .generateMap({
        source: pathToFileURL(id).href,
        includeContent: true,
        hires: true,
      })
      .toString()
    return {
      ...module,
      contents: code.toString(),
      map: composeSourceMaps(map, module.map),
    }
  }
  const imports = (
    node: ImportDeclaration,
    keep: readonly ImportDeclaration['specifiers'][number][],
  ) => {
    const specifiers = []
    const named = []
    for (const item of keep) {
      const text = source.slice(item.start, item.end)
      if (item.type === 'ImportSpecifier') named.push(text)
      else specifiers.push(text)
    }
    if (named.length) specifiers.push(`{ ${named.join(', ')} }`)
    return `import ${specifiers.join(', ')} from ${source.slice(node.source.start, node.end)}`
  }

  const functions = syntax.nodes.flatMap((node) => {
    if (
      node.type !== 'FunctionDeclaration' &&
      node.type !== 'FunctionExpression' &&
      node.type !== 'ArrowFunctionExpression'
    )
      return []
    const body = node.body
    if (body?.type !== 'BlockStatement') return []
    const directive = body.body.find(
      (item) =>
        item.type === 'ExpressionStatement' &&
        item.expression.type === 'Literal' &&
        item.expression.value === 'use background',
    )
    if (!directive) return []
    if (directive !== body.body[0])
      return fail(directive, '"use background" must be the first statement')
    const declaration = syntax.parent(node)
    if (
      node.type !== 'FunctionDeclaration' ||
      !node.id ||
      node.generator ||
      declaration?.type !== 'ExportNamedDeclaration' ||
      syntax.parent(declaration) !== syntax.program
    )
      return fail(node, '"use background" requires a named exported function declaration')
    if (!node.async) fail(node, '"use background" requires an async function')
    return [{ node, name: node.id.name, body, directive, declaration }]
  })
  if (!functions.length) return

  const workerImports = new Set<Node>()
  for (const { node, body, name, directive, declaration } of functions) {
    for (const param of node.params) {
      if (
        param.type !== 'Identifier' &&
        !(param.type === 'RestElement' && param.argument.type === 'Identifier')
      )
        fail(param, '"use background" parameters must be identifiers or a rest parameter')
    }
    if (syntax.binding(body, 'globalThis'))
      fail(node, '"use background" requires an unshadowed globalThis')

    const uses = new Set<Node>()
    for (const item of syntax.nodes) {
      if (item.start < body.start || item.end > body.end) continue
      if (
        item.type === 'ImportExpression' ||
        item.type === 'JSXElement' ||
        item.type === 'JSXFragment' ||
        item.type === 'MetaProperty' ||
        item.type === 'ThisExpression'
      )
        fail(item, '"' + item.type + '" is unavailable in a background function')
    }
    for (const use of syntax.reads) {
      if (use.start < body.start || use.end > body.end || syntax.typeOnly.has(use))
        continue
      const binding = syntax.binding(use, use.name)
      if (!binding && workerGlobals.has(use.name)) continue
      if (binding) {
        const item = binding.declaration
        if (item.start >= node.start && item.end <= node.end) continue
        const from = syntax.parent(item)
        if (
          from?.type === 'ImportDeclaration' &&
          from.importKind !== 'type' &&
          (item.type !== 'ImportSpecifier' || item.importKind !== 'type')
        ) {
          uses.add(item)
          workerImports.add(item)
          continue
        }
      }
      fail(
        use,
        '"' +
          use.name +
          '" is unavailable in a background function. Pass it as an argument or import it from a worker-safe module.',
      )
    }

    const file =
      'one-background-' +
      createHash('sha256')
        .update(relative(root, id))
        .update('\0')
        .update(name)
        .digest('hex')
        .slice(0, 20) +
      '.js'
    const worker = new SourceEdits(source)
    let previous = 0
    for (const statement of syntax.program.body) {
      const retain = statement === declaration
      const keep =
        statement.type === 'ImportDeclaration'
          ? statement.specifiers.filter((item) => uses.has(item))
          : []
      if (!retain && !keep.length) continue
      const { start, end } = statement
      worker.remove(previous, start)
      worker.appendLeft(start, '\n')
      if (
        statement.type === 'ImportDeclaration' &&
        keep.length !== statement.specifiers.length
      )
        worker.overwrite(start, end, imports(statement, keep))
      previous = end
    }
    worker.remove(previous, source.length)
    worker.remove(directive.start, directive.end)
    const entry = { file, name, importer: id, module: mappedModule(worker) }
    entries.push(entry)
    calls.push({ entry, start: body.start, end: body.end })
  }
  for (const node of syntax.imports) {
    if (!node.specifiers.some((item) => workerImports.has(item))) continue
    const keep = node.specifiers.filter(
      (item) =>
        (item.type === 'ImportSpecifier' && item.importKind === 'type') ||
        syntax
          .binding(node, item.local.name)
          ?.references.some(
            (use) =>
              !functions.some(
                ({ body }) => use.start >= body.start && use.end <= body.end,
              ),
          ),
    )
    if (!keep.length) app.remove(node.start, node.end)
    else if (keep.length !== node.specifiers.length)
      app.overwrite(node.start, node.end, imports(node, keep))
  }
  if (!entries.length) return
  if (options?.clientImport) {
    const { name, specifier } = options.clientImport
    app.append(`\nimport { call as ${name} } from ${JSON.stringify(specifier)};\n`)
  }
  const dev = await options?.bundleForDev?.(entries)
  for (const { entry, start, end } of calls) {
    const { file } = entry
    const worker = dev ? dev.workers.get(file) : file
    if (worker === undefined) throw new Error(`missing background worker: ${file}`)
    const rendered = options?.renderCall?.(entry) ?? {
      worker,
      call: `globalThis.__oneBackgroundCall(${JSON.stringify(worker)}, [...arguments])`,
    }
    app.overwrite(start, end, `{ return ${rendered.call} }`)
    // hosts that drive the function themselves, such as a camera's frame processor, find its worker here
    app.append(
      `\nObject.defineProperty(${entry.name}, Symbol.for('one.background'), { value: ${JSON.stringify(rendered.worker)} });\n`,
    )
  }
  const transformed = mappedModule(app)
  if (dev) {
    transformed.watchFiles = [...(module.watchFiles ?? []), ...dev.watchFiles]
    transformed.watchDirectories = [
      ...(module.watchDirectories ?? []),
      ...dev.watchDirectories,
    ]
  }
  return { module: transformed, entries: dev ? [] : entries }
}
