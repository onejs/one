import {
  Fragment,
  memo,
  useEffect,
  useMemo,
  useReducer,
  useState,
  type ReactNode,
} from 'react'
import { isLoaderJSXEnvelope, ServerJSX } from '../router/loaderJSX'
import { splitMarkdownBlocks, type MarkdownPart } from './markdownBlocks'
import type { JSXEnvelope } from '../router/loaderJSXTypes'
import { markdownSearch } from './markdownSearch'
import type { MarkdownBlockRenderer, MarkdownProps } from './markdownTypes'

type BlockResult = { value: ReactNode | JSXEnvelope } | { failed: true }
type BlockRequest = { promise?: Promise<unknown>; result?: BlockResult }
type RenderText = (source: string, streaming: boolean) => ReactNode

const blockRequests = new WeakMap<MarkdownBlockRenderer, Map<string, BlockRequest>>()

function requestBlock(renderer: MarkdownBlockRenderer, source: string) {
  let requests = blockRequests.get(renderer)
  if (!requests) blockRequests.set(renderer, (requests = new Map()))
  const cached = requests.get(source)
  if (cached) {
    // keep hot blocks fresh in insertion-ordered LRU map
    requests.delete(source)
    requests.set(source, cached)
    return cached
  }
  const cache = requests
  const request: BlockRequest = {}
  try {
    const value = renderer(source)
    if (value instanceof Promise) {
      request.promise = value.then(
        (value) => {
          request.result = { value }
        },
        () => {
          request.result = { failed: true }
        },
      )
    } else {
      request.result = { value }
    }
  } catch {
    request.result = { failed: true }
  }
  cache.set(source, request)
  if (cache.size > 128) {
    for (const [key, entry] of cache) {
      if (entry.result) cache.delete(key)
      if (cache.size <= 128) break
    }
  }
  return request
}

function RenderedBlock({
  renderer,
  source,
  provisional,
}: {
  renderer: MarkdownBlockRenderer
  source: string
  provisional: boolean
}) {
  const request = requestBlock(renderer, source)
  const result = request.result
  const [, settled] = useReducer((count: number) => count + 1, 0)
  useEffect(() => {
    if (result || !request.promise) return
    if (request.result) {
      settled()
      return
    }
    let active = true
    void request.promise.then(() => {
      if (active) settled()
    })
    return () => {
      active = false
    }
  }, [request, result])
  // a block still streaming or re-rendering keeps its last content instead of blinking
  const [shown, setShown] = useState<{ value: ReactNode | JSXEnvelope; faded: boolean }>()
  if (result && 'value' in result && shown?.value !== result.value)
    setShown({ value: result.value, faded: shown?.faded ?? !!request.promise })
  // a block that cannot render reads as its source; a streaming preview waits for more
  if (result && !('value' in result) && !provisional) {
    return (
      <pre className="one-markdown-block-failed">
        <code>{source}</code>
      </pre>
    )
  }
  const value = result && 'value' in result ? result.value : shown?.value
  if (value === undefined) {
    return provisional ? null : (
      <div className="one-markdown-block-pending" aria-busy="true" />
    )
  }
  return (
    <div
      className={
        (shown?.faded ?? !!request.promise)
          ? 'one-markdown-block-ready'
          : 'one-markdown-block'
      }
    >
      {isLoaderJSXEnvelope(value) ? <ServerJSX value={value} /> : value}
    </div>
  )
}

const MarkdownText = memo(function MarkdownText({
  source,
  streaming,
  renderText,
}: {
  source: string
  streaming: boolean
  renderText: RenderText
}) {
  return renderText(source, streaming)
})

type MarkdownPrefix = { source: string; parts: MarkdownPart[] }

function partitionMarkdown(
  source: string,
  streaming: boolean,
  previous?: MarkdownPrefix,
) {
  const retained = previous && source.startsWith(previous.source) ? previous : undefined
  const offset = retained?.source.length ?? 0
  const tail = splitMarkdownBlocks(source, offset)
  const parts = retained ? [...retained.parts, ...tail] : tail
  if (!streaming) return { prefix: retained, parts }
  // a component ending on a complete line seals the independent documents before it.
  for (let index = parts.length - 1; index >= (retained?.parts.length ?? 0); index--) {
    const part = parts[index]!
    if (part.kind === 'component' && part.source.endsWith('\n')) {
      return {
        prefix: {
          source: source.slice(0, part.offset + part.source.length),
          parts: parts.slice(0, index + 1),
        },
        parts,
      }
    }
  }
  return { prefix: retained, parts }
}

export function MarkdownBlocks({
  source,
  streaming,
  renderBlock,
  search,
  nativeLink,
  searchImage,
  renderText,
}: {
  source: string
  streaming: boolean
  search?: MarkdownProps['search']
  nativeLink?: MarkdownProps['onLinkPress']
  searchImage?: Parameters<typeof markdownSearch>[2]
  renderBlock?: MarkdownBlockRenderer
  renderText: RenderText
}) {
  const [prefix, setPrefix] = useState<MarkdownPrefix | undefined>(undefined)
  const parsesBlocks = !!renderBlock
  const partition = useMemo(
    () => (parsesBlocks ? partitionMarkdown(source, streaming, prefix) : undefined),
    [parsesBlocks, prefix, source, streaming],
  )
  if (partition?.prefix !== prefix) setPrefix(partition?.prefix)
  const parts: MarkdownPart[] = partition?.parts ?? [{ kind: 'text', offset: 0, source }]
  const highlight = search?.query
    ? markdownSearch(search, nativeLink, searchImage)
    : undefined
  return parts.map((part, index) => {
    // one key per block offset, so a streaming preview grows into the closed block in place
    if (part.kind === 'component' && renderBlock) {
      return (
        <RenderedBlock
          key={`block:${part.offset}`}
          source={part.source.trimEnd()}
          renderer={renderBlock}
          provisional={false}
        />
      )
    }
    if (parsesBlocks && part.kind === 'incomplete' && streaming) {
      return part.preview ? (
        <RenderedBlock
          key={`block:${part.offset}`}
          source={part.preview.trimEnd()}
          renderer={renderBlock!}
          provisional
        />
      ) : null
    }
    if (parsesBlocks && !part.source.trim()) return null
    if (highlight) {
      return (
        <Fragment key={part.offset}>
          {highlight(part.source, streaming && index === parts.length - 1)}
        </Fragment>
      )
    }
    return (
      <MarkdownText
        key={part.offset}
        source={part.source}
        streaming={streaming && index === parts.length - 1}
        renderText={renderText}
      />
    )
  })
}
