import { Children, Fragment, cloneElement, createElement, isValidElement } from 'react'
import { loadCodeHighlighter } from '../code/highlighter'
import { scanCodeLines } from '../code/scanner'
import { renderJSX } from '../router/renderLoaderJSX'
import { markdownTagDelimiter, splitMarkdownBlocks } from './markdownBlocks'
import { shouldHighlightMarkdownCode } from './markdownCode'
import { headingSlug, headingText, markdownMarkup } from './markdownMarkup'
import type { ComponentType, ReactNode } from 'react'

export type MarkdownComponents = Readonly<Record<string, ComponentType<any>>>
export type MarkdownOptions = {
  components?: MarkdownComponents
  renderCode?: (
    source: string,
    language: string | undefined,
  ) => ReactNode | Promise<ReactNode>
}

export type MarkdownHeading = { id: string; title: string; level: number }

function highlightedCode(
  source: string,
  language: string | undefined,
  tokenize: typeof scanCodeLines,
): ReactNode {
  if (!language) return source
  const lines = tokenize(source, language)
  const nodes: ReactNode[] = []
  let key = 0
  for (let i = 0; i < lines.length; i++) {
    if (i > 0) nodes.push('\n')
    for (const token of lines[i]!) {
      if (token.scope === 'plain') {
        nodes.push(token.text)
      } else {
        nodes.push(
          <span key={key++} className={`token ${token.scope}`}>
            {token.text}
          </span>,
        )
      }
    }
  }
  return nodes
}

const reservedKeys = new Set([
  '__proto__',
  'constructor',
  'prototype',
  '__oneJSX',
  'key',
  'ref',
  'children',
  'dangerouslySetInnerHTML',
])

function componentProps(name: string, attributes: string) {
  const source = attributes.trimEnd()
  const props: Record<string, unknown> = {}
  const attribute = /\s+([A-Za-z_][\w-]*)(?:\s*=\s*(?:"([^"\n]*)"|'([^'\n]*)'|(\{)))?/y
  let cursor = 0
  while (cursor < source.length) {
    attribute.lastIndex = cursor
    const match = attribute.exec(source)
    if (!match)
      throw new Error(`[one] Invalid attributes in Markdown component <${name}>`)
    const [, key, double, single, brace] = match
    if (reservedKeys.has(key) || Object.hasOwn(props, key)) {
      throw new Error(`[one] Invalid prop ${key} in Markdown component <${name}>`)
    }
    cursor = attribute.lastIndex
    if (!brace) {
      props[key] = double ?? single ?? true
      continue
    }
    const end = markdownTagDelimiter(source, cursor, '}')
    if (end === -1)
      throw new Error(`[one] Unclosed prop ${key} in Markdown component <${name}>`)
    try {
      props[key] = JSON.parse(source.slice(cursor, end), (key, value: unknown) => {
        if (
          key === '__oneJSX' ||
          key === '__proto__' ||
          key === 'constructor' ||
          key === 'prototype'
        ) {
          throw new Error(`Reserved key ${key}`)
        }
        if (typeof value === 'number' && !Number.isFinite(value)) {
          throw new Error('Numbers must be finite')
        }
        return value
      })
    } catch (error) {
      throw new Error(`[one] Prop ${key} in Markdown component <${name}> requires JSON`, {
        cause: error,
      })
    }
    cursor = end + 1
  }
  return props
}

function createRenderer(
  { components = {}, renderCode }: MarkdownOptions,
  highlight: boolean,
) {
  const headings: MarkdownHeading[] = []
  const used = new Set<string>()

  function markup(node: ReactNode): ReactNode {
    if (!isValidElement<{ children?: ReactNode; className?: string }>(node)) return node
    const tag = typeof node.type === 'string' ? node.type : undefined
    const { children, ...props } = node.props
    if (tag && /^h[1-6]$/.test(tag)) {
      const title = headingText(children)
      const slug = headingSlug(title)
      let id = slug
      for (let index = 1; used.has(id); index++) id = `${slug}-${index}`
      used.add(id)
      headings.push({ id, title, level: Number(tag[1]) })
      return createElement(
        components[tag] ?? tag,
        { ...props, key: node.key, id },
        children,
      )
    }
    if (
      tag === 'pre' &&
      isValidElement<{ className?: string; children?: string }>(children)
    ) {
      if (typeof children.props.children === 'string') {
        const code = children.props.children
        const language = children.props.className?.slice('language-'.length)
        const Pre = components.pre ?? 'pre'
        const fallback = (tokenize: typeof scanCodeLines) =>
          createElement(
            Pre,
            { ...props, key: node.key },
            cloneElement(children, {}, highlightedCode(code, language, tokenize)),
          )
        const loadHighlighter = highlight && shouldHighlightMarkdownCode(code, language)
        if (!renderCode && !loadHighlighter) return fallback(scanCodeLines)
        return createElement(
          async () => {
            const custom = await renderCode?.(code, language)
            return (
              custom ??
              fallback(loadHighlighter ? await loadCodeHighlighter() : scanCodeLines)
            )
          },
          { key: node.key },
        )
      }
    }
    const content = Children.map(children, markup)
    return tag && Object.hasOwn(components, tag)
      ? createElement(components[tag], { ...props, key: node.key }, content)
      : cloneElement(node, {}, content)
  }

  function render(source: string, depth = 0): ReactNode[] {
    if (depth > 32) throw new Error('[one] Markdown components are nested too deeply')
    return splitMarkdownBlocks(source).map((part) => {
      if (part.kind === 'incomplete')
        throw new Error('[one] Unclosed Markdown component block')
      if (part.kind === 'text') {
        return createElement(
          Fragment,
          { key: part.offset },
          markdownMarkup(part.source, false, (image, key) => (
            <img key={key} src={image.url} alt={image.alt} title={image.title} />
          )).map(markup),
        )
      }
      const Component = Object.hasOwn(components, part.name)
        ? components[part.name]
        : undefined
      if (!Component) throw new Error(`[one] Unknown Markdown component <${part.name}>`)
      const props = componentProps(part.name, part.attributes)
      return createElement(
        Component,
        { ...props, key: part.offset },
        part.children === undefined ? undefined : render(part.children, depth + 1),
      )
    })
  }

  return { render, headings }
}

export function createMarkdownRenderer(options: MarkdownOptions) {
  return createRenderer(options, false)
}

export async function renderMarkdownContent(source: string, options: MarkdownOptions) {
  const { render, headings } = createRenderer(options, true)
  return { headings, content: await renderJSX(render(source)) }
}

export async function renderMarkdownBlock(source: string, options: MarkdownOptions) {
  const parts = splitMarkdownBlocks(source.trimEnd())
  if (parts.length !== 1 || parts[0].kind !== 'component') {
    throw new Error('[one] Expected a single complete Markdown component block')
  }
  return (await renderMarkdownContent(parts[0].source, options)).content
}
