import { createHash } from 'node:crypto'
import { readFileSync, statSync } from 'node:fs'
import { pathToFileURL } from 'node:url'
import { basename, dirname, resolve } from '@one/host-paths/path'
import { SourceEdits } from './sourceEdits'
import { composeSourceMaps } from './sourceMap'
import { type Node, child, children, parseProgram, visit } from './syntaxTree'
import type { CompilerPlugin } from './types'

export function createServerFileUrls(development = false) {
  const assets = new Map<string, Blob>()
  const plugin: CompilerPlugin = {
    name: 'one:server-file-urls',
    transform: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(module, id, environment, kind) {
        const source = module.contents
        if (
          kind !== 'file' ||
          environment.name === 'workerd' ||
          typeof source !== 'string' ||
          !source.includes('import.meta.url')
        )
          return
        let program: Node
        try {
          program = parseProgram(source, id)
        } catch {
          return
        }
        const edits = new SourceEdits(source)
        const files = new Set(module.watchFiles)
        visit(program, (node) => {
          if (node.type !== 'NewExpression') return
          const callee = child(node, 'callee')
          const args = children(node, 'arguments')
          const [path, base] = args
          if (
            callee?.type !== 'Identifier' ||
            callee.name !== 'URL' ||
            args.length !== 2 ||
            !path ||
            !base
          )
            return
          const property = child(base, 'property')
          const object = child(base, 'object')
          if (
            path.type !== 'Literal' ||
            typeof path.value !== 'string' ||
            !/^\.\.?\//.test(path.value) ||
            base.type !== 'MemberExpression' ||
            base.computed === true ||
            property?.type !== 'Identifier' ||
            property.name !== 'url' ||
            object?.type !== 'MetaProperty' ||
            child(object, 'meta')?.name !== 'import'
          )
            return
          const file = resolve(dirname(id), path.value)
          if (!statSync(file, { throwIfNoEntry: false })?.isFile()) return
          files.add(file)
          if (development) {
            edits.overwrite(
              path.start,
              path.end,
              JSON.stringify(pathToFileURL(file).href),
            )
            return
          }
          const contents = readFileSync(file)
          const hash = createHash('sha256').update(contents).digest('hex').slice(0, 16)
          const url = `/resources/${hash}-${encodeURIComponent(basename(file))}`
          assets.set(url, new Blob([contents]))
          edits.overwrite(path.start, path.end, JSON.stringify('.' + url))
        })
        if (!edits.hasChanged()) return
        return {
          ...module,
          contents: edits.toString(),
          map: composeSourceMaps(
            edits
              .generateMap({ source: id, includeContent: true, hires: 'boundary' })
              .toString(),
            module.map,
          ),
          watchFiles: [...files],
        }
      },
    },
  }
  return { plugin, assets }
}
