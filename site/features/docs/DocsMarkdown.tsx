import React, { type ReactNode } from 'react'
import { Status } from '../../components/Status'
import { SubTitle } from '../site/SubTitle'
import { Figure } from '../blog/Figure'
import { Badge } from './Badge'
import { BenchmarkCharts } from '../benchmarks/BenchmarkCharts'
import { DenseBenchmarkShowcase } from '../benchmarks/DenseBenchmarkShowcase'
import { Code, CodeInline } from './Code'
import { DocExample } from './DocExamples'
import { DocsCodeBlock } from './DocsCodeBlock'
import { DocsLink } from './DocsLink'
import { LinkHeading } from './LinkHeading'
import { NativeHero } from './NativeHero'
import { Notice } from './Notice'
import { PropsTable } from './PropsTable'
import { RouteTree } from './RouteTree'
import { Table, Tbody, Td, Th, Thead, Tr } from './Table'
import { unwrapText } from './unwrapText'

const inlineTagPattern =
  /<Status\s+is=(?:"([^"]+)"|'([^']+)')(?:\s+text=(?:"([^"]+)"|'([^']+)'))?\s*\/>|<New\s*\/>/g

function coalesceStrings(nodes: ReactNode[]): ReactNode[] {
  const out: ReactNode[] = []
  for (const item of nodes) {
    if (Array.isArray(item)) {
      for (const nested of coalesceStrings(item)) {
        if (typeof nested === 'string' && typeof out[out.length - 1] === 'string') {
          out[out.length - 1] = `${out[out.length - 1] as string}${nested}`
        } else {
          out.push(nested)
        }
      }
    } else if (typeof item === 'string' && typeof out[out.length - 1] === 'string') {
      out[out.length - 1] = `${out[out.length - 1] as string}${item}`
    } else {
      out.push(item)
    }
  }
  return out
}

function expandInlineTags(node: ReactNode): ReactNode {
  if (typeof node === 'string') {
    if (!node.includes('<Status') && !node.includes('<New')) return node
    const parts: ReactNode[] = []
    let last = 0
    let idx = 0
    for (const m of node.matchAll(inlineTagPattern)) {
      const at = m.index ?? 0
      if (at > last) parts.push(node.slice(last, at))
      if (m[0].startsWith('<New')) {
        parts.push(<New key={`inline-${idx++}`} />)
      } else {
        const is = (m[1] ?? m[2]) as any
        const text = m[3] ?? m[4]
        parts.push(<Status key={`inline-${idx++}`} is={is} text={text} />)
      }
      last = at + m[0].length
    }
    if (last < node.length) parts.push(node.slice(last))
    return parts
  }
  if (Array.isArray(node)) {
    return coalesceStrings(node).map((child, i) => (
      <React.Fragment key={i}>{expandInlineTags(child)}</React.Fragment>
    ))
  }
  if (
    React.isValidElement<{ children?: ReactNode }>(node) &&
    node.props.children !== undefined
  ) {
    return React.cloneElement(node, {}, expandInlineTags(node.props.children))
  }
  return node
}

function extractText(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') return String(node)
  if (Array.isArray(node)) return node.map(extractText).join('')
  if (React.isValidElement<{ children?: ReactNode }>(node)) {
    return extractText(node.props.children)
  }
  return ''
}

const DocsParagraph = Object.assign(
  ({ children, ...props }: any) => (
    <p {...props} className="docs-p docs-paragraph">
      {expandInlineTags(children)}
    </p>
  ),
  { isDocsParagraph: true },
)

const New = () => <span className="docs-new-badge">new</span>

const IntroParagraph = ({
  children,
  disableUnwrapText,
}: {
  children?: ReactNode
  disableUnwrapText?: boolean
}) => (
  <p className="docs-intro-p">
    {disableUnwrapText ? children : unwrapText(children)}
  </p>
)

export function createDocsMarkdownComponents(codeTitles?: Map<string, string>) {
  return {
    New,
    IntroParagraph,
    Code,
    NativeHero,
    Notice,
    SubTitle,
    RouteTree,
    PropsTable,
    Status,
    Badge,
    BenchmarkCharts,
    DenseBenchmarkShowcase,
    DocExample,
    Figure,

    Card: ({
      category,
      title,
      href,
    }: {
      category?: string
      title: string
      href?: string
    }) => {
      const inner = (
        <>
          <span className="docs-card-title">{title}</span>
          {!!category && <span className="docs-card-category">{category}</span>}
        </>
      )
      if (href) {
        return (
          <DocsLink href={href} className="docs-card text-underline-none">
            {inner}
          </DocsLink>
        )
      }
      return <div className="docs-card">{inner}</div>
    },

    CardCol: ({ children }: { children?: ReactNode }) => (
      <div className="docs-card-col">{children}</div>
    ),

    Layers: ({ children }: { children?: ReactNode }) => (
      <div className="docs-cards">{children}</div>
    ),

    Layer: ({ title, children }: { title: string; children?: ReactNode }) => (
      <div className="docs-layer">
        <span className="docs-layer-title">{title}</span>
        <span className="docs-layer-body">{unwrapText(children)}</span>
      </div>
    ),

    TopicGroup: ({ title, children }: { title: string; children?: ReactNode }) => (
      <div className="docs-topic-group">
        <span className="docs-topic-group-title">{title}</span>
        <div className="docs-topic-list">{children}</div>
      </div>
    ),

    Topic: ({
      href,
      title,
      children,
    }: {
      href: string
      title: string
      children?: ReactNode
    }) => (
      <div className="docs-topic-item">
        <DocsLink href={href} className="link">
          <span className="docs-topic-link">{title}</span>
        </DocsLink>
        <span className="docs-topic-desc">{unwrapText(children)}</span>
      </div>
    ),

    h1: ({ children, ...props }: any) => (
      <h1 {...props} className="docs-h1">
        {children}
      </h1>
    ),

    h2: ({ children, ...props }: any) => (
      <h2 {...props} className="docs-h2" data-heading="">
        {expandInlineTags(children)}
      </h2>
    ),

    h3: ({ children, id, ...props }: any) => (
      <LinkHeading id={id}>
        <h3 {...props} className="docs-h3" id={id} data-heading="">
          {expandInlineTags(children)}
        </h3>
      </LinkHeading>
    ),

    h4: ({ children, ...props }: any) => (
      <h4 {...props} className="docs-h4">
        {expandInlineTags(children)}
      </h4>
    ),

    h5: ({ children, ...props }: any) => (
      <h5 {...props} className="docs-h5">
        {expandInlineTags(children)}
      </h5>
    ),

    p: DocsParagraph,

    hr: () => <hr className="docs-hr" />,

    ul: ({ children }: { children?: ReactNode }) => (
      <ul className="docs-ul">{children}</ul>
    ),

    ol: ({ children, ...props }: any) => (
      <ol {...props} className="docs-ol">
        {children}
      </ol>
    ),

    li: ({ children, ...props }: any) => (
      <li {...props} className="docs-li docs-paragraph">
        {expandInlineTags(children)}
      </li>
    ),

    a: ({ href = '', children, ...props }: any) => {
      const isExternal = typeof href === 'string' && /^https?:\/\//.test(href)
      if (isExternal) {
        return (
          <a
            href={href}
            target="_blank"
            rel="noopener noreferrer"
            className="link"
            {...props}
          >
            {children}
          </a>
        )
      }
      return (
        <DocsLink href={href} className="link" {...props}>
          {children}
        </DocsLink>
      )
    },

    strong: ({ children, ...props }: any) => (
      <strong {...props} style={{ fontWeight: 700 }}>
        {children}
      </strong>
    ),

    table: Table,
    thead: Thead,
    tbody: Tbody,
    tr: Tr,
    th: Th,
    td: ({ children, ...props }: any) => <Td {...props}>{expandInlineTags(children)}</Td>,

    img: (props: any) => {
      const heroDims: Record<string, { width: number; height: number; srcSet?: string; sizes?: string }> = {
        '/hero/duo.webp': {
          width: 820,
          height: 578,
          srcSet: '/hero/duo-sm.webp 460w, /hero/duo.webp 820w',
          sizes: '(max-width: 800px) 92vw, 720px',
        },
        '/hero/mac.webp': {
          width: 1000,
          height: 722,
          srcSet: '/hero/mac-sm.webp 560w, /hero/mac.webp 1000w',
          sizes: '(max-width: 800px) 92vw, 720px',
        },
        '/hero/tidekeep.webp': {
          width: 680,
          height: 425,
        },
      }
      const extra = typeof props.src === 'string' ? heroDims[props.src] : undefined
      return (
        <img
          loading="lazy"
          decoding="async"
          {...extra}
          {...props}
          style={{ display: 'block', maxWidth: '100%', height: 'auto', borderRadius: 12 }}
        />
      )
    },

    pre: ({ children }: any) => {
      if (React.isValidElement<{ className?: string; children?: ReactNode }>(children)) {
        const className = children.props.className ?? ''
        const language = className.startsWith('language-')
          ? className.slice('language-'.length)
          : undefined
        const codeText = extractText(children.props.children)
        const fileName = codeTitles?.get(codeText)
        return (
          <DocsCodeBlock code={codeText} language={language} fileName={fileName}>
            {children.props.children}
          </DocsCodeBlock>
        )
      }
      return <pre className="docs-code-pre">{children}</pre>
    },

    code: ({ className, children, ...rest }: any) => {
      const isInline = !className
      if (isInline) {
        return <CodeInline {...rest}>{children}</CodeInline>
      }
      return (
        <code className={className} {...rest}>
          {children}
        </code>
      )
    },

    blockquote: ({ children }: any) => (
      <blockquote className="docs-blockquote">
        <div className="docs-blockquote-text">{unwrapText(children)}</div>
      </blockquote>
    ),
  }
}
