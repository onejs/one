import { AsyncLocalStorage } from 'node:async_hooks'
import { readServerData } from '@one/bundler/request-context'
import { createRouteManifest } from '@one/route-manifest'
import { jsonExpression } from '@one/route-manifest/loaders'
import { Fragment } from 'react'
import { renderToReadableStream } from 'react-dom/server.edge'
import { controlSelectionCss } from '../style/controlSelection'
import { setServerStyleSink, styleSheetPrefix } from '../style/core'
import { earlyLinkTaps, type HydrateMode } from './earlyLinkTaps'
import { seedInitialBackStack } from './initialRoute'
import {
  createRouterRuntime,
  normalizeRouteModules,
  Root,
  type RootProps,
} from './routeContext'
import { SafeAreaProvider } from './safeAreaWeb'
import { ServerHeadInsertions, type ServerHeadInsertionCallback } from './serverHead'
import { TabsHostContext } from './tabsHostContext'
import type { StyleSlot } from '../style/types'
import type { WebClientAssets } from '@one/bundler'
import type { InitialRouteData, LoaderProps } from '@one/route-manifest/loaders'

type CollectedStyles = {
  byBucket: Map<number, Map<string, string>>
  emitted: Set<string>
}

declare global {
  var __oneServerStyles__:
    | import('node:async_hooks').AsyncLocalStorage<CollectedStyles>
    | undefined
}

const serverStyles = (globalThis.__oneServerStyles__ ??=
  new AsyncLocalStorage<CollectedStyles>())

setServerStyleSink({
  collect(atoms: readonly StyleSlot[]) {
    const store = serverStyles.getStore()
    if (!store) return
    for (const atom of atoms) {
      if (atom.bucket === undefined || atom.delivery) continue
      let bucket = store.byBucket.get(atom.bucket)
      if (!bucket) {
        bucket = new Map()
        store.byBucket.set(atom.bucket, bucket)
      }
      if (!bucket.has(atom.className)) bucket.set(atom.className, atom.rule)
    }
  },
  markEmitted(atoms: readonly StyleSlot[]) {
    const store = serverStyles.getStore()
    if (!store) return
    for (const atom of atoms) {
      if (atom.bucket === undefined || atom.delivery) continue
      store.emitted.add(atom.className)
    }
  },
})

type RuntimeStyle = { bucket: number; html: string }

function serializeRuntimeStyles(collected: CollectedStyles): RuntimeStyle[] {
  const buckets = [...collected.byBucket.keys()].sort((a, b) => a - b)
  const out: RuntimeStyle[] = []
  for (const bucket of buckets) {
    const entries = collected.byBucket.get(bucket)
    if (!entries) continue
    const names: string[] = []
    const rules: string[] = []
    for (const [className, rule] of entries) {
      if (collected.emitted.has(className)) continue
      names.push(className)
      rules.push(rule)
    }
    if (!names.length) continue
    out.push({
      bucket,
      html: `<style data-precedence="${styleSheetPrefix}${bucket.toString(36)}" data-href="${escapeAttribute(names.join(' '))}">${rules.join('').replace(/<(?=\/style)/gi, '<\\')}</style>`,
    })
  }
  return out
}

// react hoists style() tags into the head in bucket order. each runtime bucket
// joins them right after the same or nearest lower bucket, because a later
// bucket (a media query) has to come after every earlier one to win. without
// react's tags they stay at the end of the head.
function placeRuntimeStyles(head: string, styles: readonly RuntimeStyle[]) {
  const tags = [
    ...head.matchAll(
      new RegExp(
        `<style\\b[^>]*\\bdata-precedence="${styleSheetPrefix}([0-9a-z]+)"[^>]*>[\\s\\S]*?</style>`,
        'g',
      ),
    ),
  ].map((tag) => ({
    bucket: parseInt(tag[1], 36),
    start: tag.index,
    end: tag.index + tag[0].length,
  }))
  const first = tags[0]
  if (!first) return { head, rest: styles.map(({ html }) => html).join('') }
  const at = new Map<number, string>()
  for (const { bucket, html } of styles) {
    let index = first.start
    for (const tag of tags) if (tag.bucket <= bucket) index = tag.end
    at.set(index, (at.get(index) ?? '') + html)
  }
  let out = ''
  let from = 0
  for (const index of [...at.keys()].sort((a, b) => a - b)) {
    out += head.slice(from, index) + at.get(index)
    from = index
  }
  return { head: out + head.slice(from), rest: '' }
}

type DocumentProps = InitialRouteData & {
  notFound?: boolean
  loaderProps: LoaderProps
  preloads?: readonly string[]
  bootstrapPreloads?: WebClientAssets['bootstrapPreloads']
}

// ssg and ssr documents load the client after first paint by default (web.hydrate,
// or the innermost route or layout that exports hydrate)
function deferredHydration(
  mode: InitialRouteData['mode'],
  route: HydrateMode | undefined,
): Exclude<HydrateMode, 'load'> | undefined {
  if (process.env.NODE_ENV !== 'production' || (mode !== 'ssg' && mode !== 'ssr')) return
  const hydrate = route ?? process.env.ONE_HYDRATE ?? 'paint'
  return hydrate === 'paint' ? 'paint' : hydrate === 'intent' ? 'intent' : undefined
}

function escapeAttribute(value: string) {
  return value.replaceAll('&', '&amp;').replaceAll('"', '&quot;').replaceAll('<', '&lt;')
}

export function createServerApp(
  options: Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> & {
    getSetupPromise?: () => Promise<unknown>
    cacheKey?: string
  },
) {
  const manifest =
    options.manifest ??
    createRouteManifest(
      Object.keys(normalizeRouteModules(options.routes, options.routerRoot)),
    )
  let setup: Promise<unknown> | undefined
  async function renderDocument(props: DocumentProps, buffered: boolean) {
    if (props.mode !== 'ssg' && props.mode !== 'spa-shell') {
      await (setup ??= options.getSetupPromise?.())
    }
    const { loaderProps, mode, loaderData, matches, css, cssContents } = props
    const { path, search, params, subdomain } = loaderProps
    const data: InitialRouteData = {
      mode,
      loaderData,
      matches,
      css,
      loaderProps: { path, search, params, subdomain },
    }
    const runtimeManifest = props.notFound
      ? {
          ...manifest,
          pages: manifest.pages.filter(
            (page) => page.segments.at(-1)?.kind === 'notFound',
          ),
        }
      : manifest
    const runtime = createRouterRuntime({
      ...options,
      manifest: runtimeManifest,
      path: path + (search ?? ''),
      serverContext: data,
    })
    const route = runtime.navigation.entry().location.match?.route
    const layout = route
      ? undefined
      : runtime.manifest.layouts.find((item) => item.pattern === '/')
    const documentFile = runtime.manifest.document
    const routesReady = route
      ? mode === 'spa-shell'
        ? Promise.all(route.layouts.map(({ file }) => runtime.modules.load(file)))
        : runtime.modules.preload(route)
      : layout && runtime.modules.load(layout.file)
    const [Document] = await Promise.all([
      documentFile && runtime.modules.loadDocument(documentFile),
      routesReady,
    ])
    if (route && mode !== 'spa-shell') await seedInitialBackStack(runtime)
    const reactDOM = props.bootstrapPreloads?.document ?? []
    let layoutBoundaryRendered = false
    if (reactDOM.length)
      runtime.onLayoutBoundary = () => {
        layoutBoundaryRendered = true
      }
    const insertions = new Map<string, ServerHeadInsertionCallback>()
    const content = (
      <SafeAreaProvider>
        <TabsHostContext value={null}>
          <Root
            {...options}
            manifest={runtimeManifest}
            runtime={runtime}
            serverContext={data}
          />
        </TabsHostContext>
      </SafeAreaProvider>
    )
    const collectedStyles: CollectedStyles = { byBucket: new Map(), emitted: new Set() }
    const signal = loaderProps.request?.signal
    const renderOptions = {
      signal,
      // avoid splitting completed suspense boundaries into hidden reveals
      progressiveChunkSize: Infinity,
      onError(error: unknown) {
        if (!signal?.aborted || error !== signal.reason) console.error(error)
      },
    }
    const stream = await serverStyles.run(collectedStyles, async () => {
      const rendered = await renderToReadableStream(
        <ServerHeadInsertions value={insertions}>
          {Document ? <Document>{content}</Document> : content}
        </ServerHeadInsertions>,
        renderOptions,
      )
      if (buffered) await rendered.allReady
      return rendered
    })
    let head = ''
    if (insertions.size) {
      const elements = Array.from(insertions, ([id, callback]) => (
        <Fragment key={id}>{callback()}</Fragment>
      ))
      const contents = await renderToReadableStream(elements, renderOptions)
      head = await new Response(contents).text()
    }
    data.postRenderData = readServerData()
    const stylePreloads: string[] = []
    const styles = (css ?? []).map((href, index) => {
      const value = cssContents?.[index]
      if (value) return `<style>${value.replace(/<(?=\/style)/gi, '<\\')}</style>`
      const escaped = escapeAttribute(href)
      stylePreloads.push(`<link rel="preload" as="style" href="${escaped}">`)
      return `<link rel="stylesheet" href="${escaped}">`
    })
    const stylePreloadHtml = stylePreloads.join('')
    const runtimeStyles = serializeRuntimeStyles(collectedStyles)
    const entry = props.preloads?.[0]
    const pageMatch = matches?.at(-1)
    const initialMatches =
      matches &&
      pageMatch &&
      loaderData !== undefined &&
      Object.is(pageMatch.loaderData, loaderData)
        ? [...matches.slice(0, -1), { ...pageMatch, loaderData: undefined }]
        : matches
    const boot = `<script>globalThis.__one_server_context__=${jsonExpression({ ...data, matches: initialMatches, cacheKey: options.cacheKey }, true)};</script>`
    const skewProtection =
      process.env.NODE_ENV === 'production' && process.env.ONE_SKEW_PROTECTION !== 'false'
    return frameDocument(stream, runtimeStyles, (document) => {
      const bootstrap = new Set([
        ...(props.bootstrapPreloads?.common ?? []),
        ...(document ? reactDOM : []),
      ])
      // a layout-first slot needs react dom. give the stylesheets precedence in the head.
      const preloads = new Set([
        ...(props.preloads ?? []),
        ...(layoutBoundaryRendered ? reactDOM : []),
      ])
      const preloadLink = (href: string) =>
        `<link rel="modulepreload" href="${escapeAttribute(href)}">`
      const hydrate = deferredHydration(
        mode,
        route &&
          [...route.layouts, route].reduce<HydrateMode | undefined>(
            (found, { file }) => runtime.modules.getLoaded(file)?.hydrate ?? found,
            undefined,
          ),
      )
      if (document && entry && hydrate) {
        const deferred = {
          mode: hydrate,
          preloads: [
            ...bootstrap,
            ...[...preloads].filter((href) => !bootstrap.has(href)),
          ],
          entry,
        }
        return {
          early:
            stylePreloadHtml +
            `<script>${earlyLinkTaps(skewProtection, deferred)}</script>`,
          resources:
            head +
            `<style>@layer {${controlSelectionCss}}</style>` +
            boot +
            styles.join(''),
        }
      }
      return {
        early:
          stylePreloadHtml +
          `<script>${earlyLinkTaps(skewProtection, entry && mode !== 'spa' ? 'load' : undefined)}</script>` +
          [...bootstrap].map(preloadLink).join(''),
        // after the app head: an early <style> takes the place react expects
        // for the app's own first <style> and fails hydration.
        resources:
          head +
          `<style>@layer {${controlSelectionCss}}</style>` +
          boot +
          styles.join('') +
          [...preloads]
            .filter((href) => !bootstrap.has(href))
            .map(preloadLink)
            .join('') +
          (entry
            ? `<script type="module" src="${escapeAttribute(entry)}"></script>`
            : ''),
      }
    })
  }
  return {
    async render(props: DocumentProps) {
      const { reader, decoder, prefix, suffix, end } = await renderDocument(props, true)
      let html = prefix
      if (!end) {
        for (let chunk = await reader.read(); !chunk.done; chunk = await reader.read()) {
          html += decoder.decode(chunk.value, { stream: true })
        }
        html += decoder.decode()
      }
      return (html + suffix).toWellFormed()
    },
    async renderStream(props: DocumentProps) {
      return streamDocument(await renderDocument(props, false))
    },
  }
}

// react writes what it hoists before a root without its own <html>. One moves the tags its
// own runtime hoists too, and leaves styles and scripts, whose attributes mark them, in place
const hoistedTag =
  /(<title\b[^>]*>[^<]*<\/title>|<meta\b(?![^>]*\sitemprop=)[^>]*>|<link\b(?![^>]*\sitemprop=)(?![^>]*\srel="stylesheet")[^>]*>)|<link\b[^>]*\sdata-precedence=[^>]*>|<style\b[^>]*\sdata-precedence=[^>]*>[\s\S]*?<\/style>|<script\b[^>]*\sasync=[^>]*><\/script>/y
const unfinishedTag =
  /^(?:<[^>]*|<(title|style|script)\b[^>]*>(?![\s\S]*<\/\1>)[\s\S]*)?$/

function splitHoisted(html: string) {
  let head = ''
  let body = ''
  let end = 0
  hoistedTag.lastIndex = 0
  for (let tag = hoistedTag.exec(html); tag; tag = hoistedTag.exec(html)) {
    if (tag[1]) head += tag[1]
    else body += tag[0]
    end = hoistedTag.lastIndex
  }
  return {
    head,
    body: body + html.slice(end),
    unfinished: unfinishedTag.test(html.slice(end)),
  }
}

async function frameDocument(
  stream: ReadableStream<Uint8Array>,
  runtimeStyles: readonly RuntimeStyle[],
  links: (document: boolean) => { early: string; resources: string },
) {
  const reader = stream.getReader()
  const decoder = new TextDecoder()
  let prefix = ''
  let end = false
  let insert: RegExpExecArray | null = null
  let document = false
  do {
    const chunk = await reader.read()
    end = chunk.done === true
    prefix += decoder.decode(chunk.value, { stream: !end })
    document = /^<!doctype html>/i.test(prefix)
    if (document) {
      for (const tag of prefix.matchAll(
        /<!--[\s\S]*?(?:-->|$)|<(script|style|title|noscript)\b[^>]*>[\s\S]*?(?:<\/\1\s*>|$)|(<\/head>|<body(?:\s+[^>]*)?>)/gi,
      )) {
        if (!tag[2]) continue
        insert = tag
        break
      }
    }
  } while (
    !end &&
    (prefix.length < 15 || (document ? !insert : splitHoisted(prefix).unfinished))
  )

  const { early, resources } = links(document)
  const trailing = runtimeStyles.map(({ html }) => html).join('')
  let suffix = ''
  if (!document) {
    const { head, body } = splitHoisted(prefix)
    prefix = `<!doctype html><html><head><meta charset="utf-8">${early}${head}${resources}${trailing}</head><body><div id="__one-root">${body}`
    suffix = '</div></body></html>'
  } else if (insert) {
    if (insert[0][1] === '/') {
      const placed = placeRuntimeStyles(prefix.slice(0, insert.index), runtimeStyles)
      prefix = placed.head + prefix.slice(insert.index)
      const at = placed.head.length
      const head = early ? prefix.slice(0, at) : ''
      const open = /<head(?:\s+[^>]*)?>/i.exec(head)
      let after = at
      if (open) {
        after = open.index + open[0].length
        for (const tag of head.matchAll(
          /<!--[\s\S]*?-->|<(script|style|title|noscript)\b[^>]*>[\s\S]*?<\/\1\s*>|(<meta\b[^>]*>)/gi,
        )) {
          if (tag[2] && /\s(?:charset|http-equiv)\s*=/i.test(tag[2]))
            after = tag.index + tag[0].length
        }
      }
      prefix =
        prefix.slice(0, after) +
        early +
        prefix.slice(after, at) +
        resources +
        placed.rest +
        prefix.slice(at)
    } else {
      const at = insert.index
      prefix =
        prefix.slice(0, at) +
        `<head>${early}${resources}${trailing}</head>` +
        prefix.slice(at)
    }
  }
  return { reader, decoder, prefix, suffix, end }
}

function streamDocument({
  reader,
  decoder,
  prefix,
  suffix,
  end,
}: Awaited<ReturnType<typeof frameDocument>>) {
  const encoder = new TextEncoder()
  return new ReadableStream<Uint8Array>({
    start(controller) {
      controller.enqueue(encoder.encode(prefix))
      if (end) {
        if (suffix) controller.enqueue(encoder.encode(suffix))
        controller.close()
      }
    },
    async pull(controller) {
      const chunk = await reader.read()
      if (chunk.done) {
        const tail = decoder.decode() + suffix
        if (tail) controller.enqueue(encoder.encode(tail))
        controller.close()
      } else {
        const contents = decoder.decode(chunk.value, { stream: true })
        if (contents) controller.enqueue(encoder.encode(contents))
      }
    },
    cancel: (reason) => reader.cancel(reason),
  })
}
