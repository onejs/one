import { createHash } from 'node:crypto'
import { parse, type Comment } from 'acorn'
import { simple } from 'acorn-walk'

const buildPath =
  /(?<![\w./-])(?:file:\/\/)?(?:\/Users\/|\/home\/|\/Volumes\/|[A-Za-z]:\\(?:Users|build)\\)[^\0\r\n"'`<>]{1,200}/g

// every emscripten artifact names its virtual filesystem home, which is runtime data.
const emscriptenHome = '/home/web_user'

export function javaScriptSourceProtectionFailures(
  source: string,
  publicRuntimePaths: ReadonlySet<string> = new Set(),
): string[] {
  const failures: string[] = []
  const fail = (message: string) => failures.push(message)
  if (
    [...source.matchAll(buildPath)].some(
      ([path]) => path !== emscriptenHome && !publicRuntimePaths.has(path),
    )
  )
    fail('JavaScript contains build-machine paths')
  try {
    const comments: Comment[] = []
    let previous = 0
    let formattedGaps = 0
    const gapBefore = ({ start, end }: { start: number; end: number }) => {
      if (previous !== start) {
        const gap = source.slice(previous, start)
        // bundle metadata footers are line-delimited.
        const footer = gap === '\n' && source.startsWith('globalThis.__', start)
        if (!footer && /\n|[\t ]{2,}/.test(gap)) formattedGaps++
      }
      previous = end
    }
    const options = {
      ecmaVersion: 'latest',
      allowReturnOutsideFunction: true,
      onToken: gapBefore,
      onComment(block, value, start, end) {
        comments.push({ type: block ? 'Block' : 'Line', value, start, end })
        gapBefore({ start, end })
      },
    } satisfies import('acorn').Options
    let program: ReturnType<typeof parse>
    try {
      program = parse(source, { ...options, sourceType: 'module' })
    } catch {
      previous = formattedGaps = 0
      comments.length = 0
      program = parse(source, { ...options, sourceType: 'script' })
    }
    simple(program, {
      Property(node) {
        if (node.computed) return
        const name =
          node.key.type === 'Identifier'
            ? node.key.name
            : node.key.type === 'Literal' && typeof node.key.value === 'string'
              ? node.key.value
              : undefined
        if (name !== 'sourceMap') return
        const text =
          node.value.type === 'Literal' && typeof node.value.value === 'string'
            ? node.value.value
            : node.value.type === 'TemplateLiteral' && !node.value.expressions.length
              ? node.value.quasis[0]?.value.cooked
              : undefined
        if (!text) return
        let map: unknown
        try {
          map = JSON.parse(text)
        } catch {
          return
        }
        if (
          map &&
          typeof map === 'object' &&
          Reflect.get(map, 'version') === 3 &&
          (typeof Reflect.get(map, 'mappings') === 'string' ||
            Array.isArray(Reflect.get(map, 'sources')))
        )
          fail('JavaScript embeds a source map')
      },
    })
    const interpreterEnd = source.startsWith('#!') ? comments[0].end : 0
    for (const comment of comments) {
      if (comment.start < interpreterEnd) continue
      // tree-shaking directives carry no authored source and are emitted by minifiers.
      if (/^\s*[@#]__(?:PURE|NO_SIDE_EFFECTS)__\s*$/.test(comment.value)) continue
      // the inert metro receipt contains only the version and digest of the surrounding bundle.
      const receipt =
        /^ peach\.preparedBoot=\{"metroVersion":\d+,"bundleHash":"([a-f0-9]{64})"\}$/.exec(
          comment.value,
        )
      if (
        receipt &&
        comment.type === 'Line' &&
        source[comment.start - 1] === '\n' &&
        createHash('sha256')
          .update(source.slice(0, comment.start - 1))
          .update(source.slice(comment.end))
          .digest('hex') === receipt[1]
      )
        continue
      if (/[@#]\s*source(?:Mapping)?URL\s*=/.test(comment.value)) {
        fail('source map or source URL comment')
      } else if (/\b(?:packages|src)\//.test(comment.value)) {
        fail('source module path comment')
      } else if (
        !/^(?:!|\*?\s*(?:@license|@preserve|license|copyright|SPDX-))/i.test(
          comment.value,
        )
      ) {
        fail('unminified source comment')
        break
      }
    }
    if (formattedGaps > 3) fail('JavaScript retains source formatting')
  } catch (error) {
    fail(
      `JavaScript cannot be parsed: ${error instanceof Error ? error.message : String(error)}`,
    )
  }
  return failures
}

export function assertJavaScriptSourceProtection(
  label: string,
  source: string,
  publicRuntimePaths?: ReadonlySet<string>,
): void {
  const failures = javaScriptSourceProtectionFailures(source, publicRuntimePaths)
  if (failures.length) throw new Error(`${label}: ${failures.join('; ')}`)
}

// match the executable inline surfaces; data scripts are preserved verbatim.
export function* inlineJavaScriptSources(html: string): Generator<string> {
  for (const script of html.matchAll(/<script\b([^>]*)>([\s\S]*?)<\/script\s*>/gi)) {
    const attributes = new Map<string, string>()
    for (const attribute of script[1].matchAll(
      /([^\s=/>]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'=<>`]+)))?/g,
    )) {
      const name = attribute[1].toLowerCase()
      if (!attributes.has(name))
        attributes.set(name, attribute[2] ?? attribute[3] ?? attribute[4] ?? '')
    }
    const type = (attributes.get('type') ?? '').split(';', 1)[0].trim().toLowerCase()
    if (
      attributes.has('src') ||
      (type &&
        type !== 'module' &&
        !/^(?:application|text)\/(?:x-)?(?:java|ecma)script$|^text\/(?:javascript1\.[0-5]|jscript|livescript)$/.test(
          type,
        ))
    )
      continue
    if (script[2].trim()) yield script[2]
  }
}
