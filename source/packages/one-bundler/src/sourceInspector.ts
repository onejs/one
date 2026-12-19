import { existsSync } from 'node:fs'
import { join, posix } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { SourceEdits } from './sourceEdits'
import { applySourceEdits } from './sourceSyntax'
import { type Node, child, children, parseProgram, visit } from './syntaxTree'
import type { CompilerPlugin } from './types'

const sourceAttribute = 'data-one-source'
const domTags = new Set(
  (
    'a abbr address area article aside audio b base bdi bdo blockquote body br button canvas caption cite code col colgroup data datalist dd del details dfn dialog div dl dt em embed fieldset figcaption figure footer form h1 h2 h3 h4 h5 h6 head header hgroup hr html i iframe img input ins kbd label legend li link main map mark menu meta meter nav noscript object ol optgroup option output p picture pre progress q rp rt ruby s samp script search section select slot small source span strong style sub summary sup table tbody td template textarea tfoot th thead time title tr track u ul var video wbr ' +
    'svg animate animateMotion animateTransform circle clipPath defs desc ellipse feBlend feColorMatrix feComponentTransfer feComposite feConvolveMatrix feDiffuseLighting feDisplacementMap feDistantLight feDropShadow feFlood feFuncA feFuncG feFuncR feGaussianBlur feImage feMerge feMergeNode feMorphology feOffset fePointLight feSpecularLighting feSpotLight feTile feTurbulence filter foreignObject g image line linearGradient marker mask metadata mpath path pattern polygon polyline radialGradient rect set stop switch symbol text textPath tspan use view'
  ).split(' '),
)

function normalizePath(path: string) {
  return posix.normalize(posixSeparators(path))
}

export function resolveEditorFilePath(file: string, root: string) {
  const projectPath = normalizePath(join(root, file))
  return existsSync(projectPath) ? projectPath : file
}

export function sourceInspector(root: string): CompilerPlugin {
  const project = normalizePath(root)
  return {
    name: 'one:source-inspector',
    transform: {
      filter: /\.[jt]sx$/,
      run(module, id, environment) {
        if (
          environment.mode !== 'development' ||
          environment.platform !== 'web' ||
          typeof module.contents !== 'string' ||
          id.includes('node_modules') ||
          id.includes('dist') ||
          id.includes('build')
        ) {
          return
        }
        const code = module.contents
        if (!code.includes('<') || !code.includes('>')) return
        let program: Node
        try {
          program = parseProgram(code, id)
        } catch {
          return
        }
        const file = normalizePath(id)
        const location = file.startsWith(`${project}/`)
          ? file.slice(project.length)
          : file
        const sourceLocation = location.replaceAll('&', '&amp;').replaceAll('"', '&quot;')
        const edited = new SourceEdits(code)
        let line = 1
        let lineStart = 0
        let lineEnd = code.indexOf('\n')
        visit(program, (node) => {
          if (node.type !== 'JSXOpeningElement') return
          const name = child(node, 'name')
          if (!name || name.type === 'JSXNamespacedName') return
          const property = child(name, 'property')
          if (name.type === 'JSXMemberExpression') {
            if (property?.name === 'Fragment') return
          } else if (
            name.name === 'Fragment' ||
            (/^[a-z]/.test(String(name.name)) && !domTags.has(String(name.name)))
          ) {
            return
          }
          if (
            children(node, 'attributes').some((attribute) => {
              const attributeName = child(attribute, 'name')
              return (
                attribute.type === 'JSXAttribute' &&
                attributeName?.type === 'JSXIdentifier' &&
                attributeName.name === sourceAttribute
              )
            })
          )
            return
          while (lineEnd >= 0 && lineEnd < node.start) {
            line++
            lineStart = lineEnd + 1
            lineEnd = code.indexOf('\n', lineStart)
          }
          edited.appendLeft(
            child(node, 'typeArguments')?.end ?? name.end,
            ` ${sourceAttribute}="${sourceLocation}:${line}:${node.start - lineStart + 1}"`,
          )
        })
        if (edited.hasChanged()) return applySourceEdits(module, id, edited)
      },
    },
  }
}
