import { join } from '@one/bundler/host-paths'
import { SourceEdits } from '@one/bundler/source-edits'
import { nativeAppInput } from '@one/native-engine/app-input'
import {
  encodeStaticTemplate,
  staticTemplateTags,
  type StaticTemplateNode,
} from '@one/runtime/core/web/static-template'
import {
  analyzeSource,
  applySourceEdits,
  prependModuleStatements,
  type SourceSyntax,
} from '../../one-bundler/src/sourceSyntax'
import { styleLiteral } from '../../one-bundler/src/styleLiteral'
import type { CompilerPlugin } from '@one/bundler'
import type { JSXElement, Node } from '@one/bundler/oxc'

const runtime = nativeAppInput(
  join(import.meta.dir, '../../one-runtime/src/core/web/static-template.ts'),
)
const literalAttributes = new Set(['dir', 'id', 'lang', 'role', 'title'])
// oxc leaves JSX text and attribute strings undecoded, so one that may hold an HTML
// entity stays with the JSX transform, which decodes it
const htmlEntity = /&#?\w+;/
type TemplateExtraction = {
  nodes: StaticTemplateNode[]
  textSlots: number[]
  readsStyles: boolean
  literalClasses?: ReadonlyMap<string, string>
  syntax: SourceSyntax
}

function textChild(value: string) {
  const lines = value.replaceAll('\t', ' ').split(/\r\n?|\n/)
  const lastText = lines.findLastIndex((line) => /[^ ]/.test(line))
  let text = ''
  for (let index = 0; index < lines.length; index++) {
    let line = lines[index]
    if (index > 0) line = line.replace(/^ +/, '')
    if (index < lines.length - 1) line = line.replace(/ +$/, '')
    if (line && index < lastText) line += ' '
    text += line
  }
  return text
}

function staticNodes(
  element: JSXElement,
  parent: number,
  extraction: TemplateExtraction,
) {
  const { nodes, textSlots, syntax } = extraction
  const { name, attributes } = element.openingElement
  if (name.type !== 'JSXIdentifier' || !staticTemplateTags.has(name.name)) return false
  const props: NonNullable<StaticTemplateNode['props']> = {}
  for (const attribute of attributes) {
    if (attribute.type === 'JSXSpreadAttribute') {
      const { argument } = attribute
      if (
        argument.type !== 'Identifier' ||
        syntax.binding(argument, argument.name)?.scope !== syntax.top
      )
        return false
      const name = extraction.literalClasses?.get(argument.name)
      if (name === undefined) return false
      props.className = name
      extraction.readsStyles = true
      continue
    }
    if (attribute.name.type !== 'JSXIdentifier') return false
    const { name: key } = attribute.name
    const { value: raw } = attribute
    const value =
      raw?.type === 'JSXExpressionContainer'
        ? styleLiteral(raw.expression)
        : raw?.type === 'Literal' &&
            typeof raw.value === 'string' &&
            !raw.value.includes('\n') &&
            !htmlEntity.test(raw.value)
          ? raw.value
          : raw === null
            ? true
            : undefined
    if (key === 'className' && typeof value === 'string') props.className = value
    else if (
      key === 'style' &&
      value &&
      typeof value === 'object' &&
      !Array.isArray(value)
    )
      props.style = value
    else if (
      (literalAttributes.has(key) && typeof value === 'string') ||
      ((key.startsWith('data-') || key.startsWith('aria-')) &&
        (typeof value === 'string' ||
          typeof value === 'number' ||
          typeof value === 'boolean'))
    )
      props[key] = value
    else return false
  }
  nodes.push({ parent, tag: name.name, props })
  const slot = nodes.length
  const children: (Node | string)[] = []
  for (const child of element.children) {
    if (child.type === 'JSXText') {
      if (htmlEntity.test(child.value)) return false
      const text = textChild(child.value)
      if (text) children.push(text)
    } else if (child.type === 'JSXExpressionContainer') {
      if (child.expression.type !== 'JSXEmptyExpression') children.push(child.expression)
    } else children.push(child)
  }
  for (const child of children) {
    if (typeof child !== 'string' && child.type === 'JSXElement') {
      if (!staticNodes(child, slot, extraction)) return false
    } else {
      const value = typeof child === 'string' ? child : styleLiteral(child)
      if (value === undefined) {
        if (
          children.length !== 1 ||
          typeof child === 'string' ||
          syntax.nodes.some(
            (node) =>
              node.start >= child.start &&
              node.end <= child.end &&
              (node.type === 'JSXElement' || node.type === 'JSXFragment'),
          )
        )
          return false
        textSlots.push(nodes.length)
        nodes.push({ parent: slot, tag: '#text', text: '' })
      } else if (value !== null && typeof value === 'object') return false
      else if (typeof value === 'number' || (typeof value === 'string' && value))
        nodes.push({ parent: slot, tag: '#text', text: String(value) })
    }
  }
  return true
}

export function staticTemplateCompiler(
  classesForFile: (file: string) => ReadonlyMap<string, string> | undefined = () =>
    undefined,
): CompilerPlugin {
  return {
    name: 'one:static-templates',
    transform: {
      filter: /\.[cm]?[jt]sx$/,
      run(module, file, environment, kind) {
        const source = module.contents
        if (
          kind !== 'file' ||
          environment.mode !== 'production' ||
          typeof source !== 'string' ||
          /[/\\]node_modules[/\\]/.test(file) ||
          /@jsx\b|@jsx(?:ImportSource|Runtime|Frag)\b/.test(source)
        )
          return
        const syntax = analyzeSource(module, file, source)
        if (
          syntax.program.body.some(
            (node) => node.type === 'ExpressionStatement' && node.directive === 'use dom',
          )
        )
          return

        const literalClasses = classesForFile(file)
        const edits = new SourceEdits(source)
        const register = syntax.uid('registerStaticTemplate')
        const define = syntax.uid('defineStaticTemplate')
        const memoize = syntax.uid('memoizeStaticTemplate')
        const declarations: string[] = []
        let lazy = false
        let replacedThrough = 0
        for (const node of syntax.nodes) {
          if (node.type !== 'JSXElement' || node.start < replacedThrough) continue
          const nodes: StaticTemplateNode[] = []
          const textSlots: number[] = []
          const extraction = {
            nodes,
            textSlots,
            literalClasses,
            readsStyles: false,
            syntax,
          }
          if (!staticNodes(node, 0, extraction) || nodes.length < 2) continue

          const record = syntax.uid('templateRecord')
          const bytes = Buffer.from(encodeStaticTemplate(nodes)).toString('base64')
          declarations.push(
            record +
              '=' +
              define +
              '(' +
              JSON.stringify(bytes) +
              ',' +
              nodes.length +
              ',' +
              JSON.stringify(textSlots) +
              ')',
          )
          const parent = syntax.parent(node)
          const braces =
            parent?.type === 'JSXElement' ||
            parent?.type === 'JSXFragment' ||
            parent?.type === 'JSXAttribute'
          if (textSlots.length) {
            edits.appendLeft(node.start, (braces ? '{' : '') + register + '(')
            edits.prependLeft(node.end, ',' + record + ')' + (braces ? '}' : ''))
          } else {
            const id = syntax.uid('staticTemplate')
            const jsx = source.slice(node.start, node.end)
            if (extraction.readsStyles) {
              lazy = true
              declarations.push(id + '=' + memoize + '(()=>(' + jsx + '),' + record + ')')
            } else declarations.push(id + '=' + register + '(' + jsx + ',' + record + ')')
            const use = id + (extraction.readsStyles ? '()' : '')
            edits.overwrite(node.start, node.end, braces ? '{' + use + '}' : use)
          }
          replacedThrough = node.end
        }
        if (!declarations.length) return
        const imports = [
          'registerStaticTemplate as ' + register,
          'defineStaticTemplate as ' + define,
          ...(lazy ? ['memoizeStaticTemplate as ' + memoize] : []),
        ]
        prependModuleStatements(
          edits,
          syntax,
          'import {' +
            imports.join(',') +
            '} from ' +
            JSON.stringify(runtime) +
            ';\nconst ' +
            declarations.join(',\n') +
            ';\n',
        )
        return applySourceEdits(module, file, edits)
      },
    },
  }
}
