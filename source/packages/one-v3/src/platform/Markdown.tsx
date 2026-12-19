import './markdown.css'
import './markdown.web.css'
import {
  memo,
  useCallback,
  useContext,
  useId,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import {
  getCodeHighlighter,
  getInitialCodeHighlighter,
  subscribeCodeHighlighter,
} from '../code/highlighter'
import { shouldHighlightMarkdownCode } from './markdownCode'
import { markdownMarkup, splitMarkdownChunks } from './markdownMarkup'
import { markdownRootProps } from './markdownRoot'
import { MarkdownBlocks } from './renderMarkdownBlocks'
import { GalleryImages } from './ui/mediaViewerContext'
import type { CodeLine } from '../code/types'
import type { MarkdownProps } from './markdownTypes'

export type { MarkdownProps } from './markdownTypes'

export function prefetchMarkdown(_source: string, _streaming = false): void {}

const subscribeToPlainCode = () => () => {}

function renderCodeLine(line: CodeLine, index: number, newline: boolean, live: boolean) {
  return (
    <span key={index} className={live ? 'one-md-word' : undefined}>
      {line.map(({ text, scope }, tokenIndex) =>
        scope === 'plain' ? (
          text
        ) : (
          <span key={tokenIndex} className={`one-md-tok-${scope}`}>
            {text}
          </span>
        ),
      )}
      {newline ? '\n' : null}
    </span>
  )
}

function StreamingCode({
  source,
  language,
  tokenize,
}: {
  source: string
  language?: string
  tokenize: ReturnType<typeof getCodeHighlighter>
}) {
  const [previous, setPrevious] = useState<{
    source: string
    language: string | undefined
    tokenize: typeof tokenize
    lines: CodeLine[]
    elements: ReactNode[]
  } | null>(null)
  if (
    previous?.source === source &&
    previous.language === language &&
    previous.tokenize === tokenize
  )
    return previous.elements
  const lines = tokenize(source, language)
  const elements = lines.map((line, index) => {
    const newline = index < lines.length - 1
    const old = previous?.lines[index]
    if (
      previous &&
      old &&
      newline === index < previous.lines.length - 1 &&
      old.length === line.length &&
      line.every(
        ({ text, scope }, token) =>
          old[token]?.text === text && old[token].scope === scope,
      )
    )
      return previous.elements[index]
    return renderCodeLine(line, index, newline, true)
  })
  setPrevious({ source, language, tokenize, lines, elements })
  return elements
}

function MarkdownCode({
  source,
  language,
  live,
}: {
  source: string
  language?: string
  live: boolean
}) {
  const highlight = shouldHighlightMarkdownCode(source, language)
  const tokenize = useSyncExternalStore(
    highlight ? subscribeCodeHighlighter : subscribeToPlainCode,
    highlight ? getCodeHighlighter : getInitialCodeHighlighter,
    getInitialCodeHighlighter,
  )
  return live ? (
    <StreamingCode {...{ source, language, tokenize }} />
  ) : (
    tokenize(source, language).map((line, index, lines) =>
      renderCodeLine(line, index, index < lines.length - 1, false),
    )
  )
}

function MarkdownImage({
  url,
  alt,
  title,
  align,
  width,
}: {
  url: string
  alt: string
  title?: string
  align?: 'left' | 'right'
  width?: string
}) {
  const gallery = useContext(GalleryImages)
  const id = useId()
  const button = useRef<HTMLButtonElement>(null)
  useLayoutEffect(() => {
    const node = button.current
    if (!gallery || !node) return
    gallery.show(id, node, [{ id, url, title: title ?? (alt || undefined) }])
    return () => gallery.show(id, node, [])
  }, [alt, gallery, id, title, url])
  const picture = <img src={url} alt={alt} title={title} decoding="async" />
  // an html image with align floats beside its paragraph at its authored width
  const className = align
    ? `one-markdown-image one-markdown-image-${align}`
    : 'one-markdown-image'
  const style = align
    ? { float: align, width: width?.endsWith('%') ? width : width ? Number(width) : 120 }
    : undefined
  if (!gallery)
    return (
      <span className={className} style={style}>
        {picture}
      </span>
    )
  return (
    <button
      ref={button}
      type="button"
      className={className}
      style={style}
      aria-label={alt || 'Open image'}
      onClick={(event) => {
        const source = event.currentTarget.querySelector('img')
        if (source) gallery.open(id, source)
      }}
    >
      {picture}
    </button>
  )
}

const MarkdownChunkView = memo(function MarkdownChunkView({
  source,
  streaming,
  renderText,
}: {
  source: string
  streaming: boolean
  renderText: (source: string, streaming: boolean) => ReactNode
}) {
  return renderText(source, streaming)
})

function MarkdownChunks({
  source,
  streaming,
  renderText,
}: {
  source: string
  streaming: boolean
  renderText: (source: string, streaming: boolean) => ReactNode
}) {
  const chunks = useMemo(() => splitMarkdownChunks(source), [source])
  return chunks.map((chunk, index) => (
    <MarkdownChunkView
      key={chunk.offset}
      source={chunk.source}
      streaming={streaming && index === chunks.length - 1}
      renderText={renderText}
    />
  ))
}

export function Markdown({
  source,
  search,
  className,
  inset,
  streaming = false,
  onLinkPress,
  renderBlock,
  userSelect,
}: MarkdownProps) {
  const renderText = useCallback(
    (source: string, streaming: boolean) =>
      markdownMarkup(
        source,
        streaming,
        (image, key) => <MarkdownImage key={key} {...image} />,
        (source, language, live) => (
          <MarkdownCode source={source} language={language} live={live} />
        ),
      ),
    [],
  )
  const renderChunks = useCallback(
    (source: string, streaming: boolean) => (
      <div className="one-markdown-text">
        <MarkdownChunks {...{ source, streaming, renderText }} />
      </div>
    ),
    [renderText],
  )
  return (
    <div
      {...markdownRootProps({ className, inset, userSelect })}
      onClick={
        onLinkPress &&
        ((event) => {
          if (
            event.defaultPrevented ||
            event.button !== 0 ||
            event.metaKey ||
            event.ctrlKey ||
            event.shiftKey ||
            event.altKey ||
            !(event.target instanceof Element)
          )
            return
          const anchor = event.target.closest('a')
          if (!anchor || anchor.hasAttribute('download')) return
          event.preventDefault()
          onLinkPress(anchor.href)
        })
      }
    >
      <MarkdownBlocks
        search={search}
        searchImage={(image, key) => <MarkdownImage key={key} {...image} />}
        source={source}
        streaming={streaming}
        renderBlock={renderBlock}
        renderText={renderChunks}
      />
    </div>
  )
}
